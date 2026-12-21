#include "FlashforgePrinterAgent.hpp"

#include "NetworkAgentFactory.hpp"
#include "FlashforgeAccount.hpp"
#include "libslic3r/AppConfig.hpp"
#include "libslic3r/Preset.hpp"
#include "libslic3r/PresetBundle.hpp"
#include "libslic3r/Utils.hpp"
#include "slic3r/GUI/GUI_App.hpp"
#include "slic3r/GUI/MainFrame.hpp"
#include "slic3r/GUI/DeviceCore/DevStorage.h"

#include <boost/algorithm/string.hpp>
#include <boost/uuid/uuid.hpp>
#include <boost/uuid/uuid_generators.hpp>
#include <boost/uuid/uuid_io.hpp>
#include <openssl/evp.h>
#include <fstream>
#include <boost/filesystem.hpp>
#include <boost/log/trivial.hpp>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <regex>
#ifdef __APPLE__
#include <malloc/malloc.h>
#endif

namespace fs = boost::filesystem;
using json   = nlohmann::json;

namespace Slic3r {

namespace {

constexpr const char* kAgentVersion = "0.1.0";
constexpr int         kDefaultPort  = 8898;
constexpr int         kTimeoutShort = 5000;  // ms, control commands and status
constexpr int         kTimeoutLong  = 15000; // ms, listing and connecting
constexpr const char* kNoCode       = "88888888"; // the placeholder Orca puts in when the user gave none

std::string S(const char* s) { return s ? std::string(s) : std::string(); }
bool        is_open(const char* s) { return s && (std::strcmp(s, "open") == 0 || std::strcmp(s, "on") == 0); }

// ------------------------------------------------------------------------------------------
// The official plugin, loaded once per process.
// ------------------------------------------------------------------------------------------
class Plugin
{
public:
    static Plugin& get()
    {
        static Plugin p;
        return p;
    }

    fnet::FlashNetworkIntfc* api()
    {
        ensure_loaded();
        return m_api.get();
    }
    const std::string& error()
    {
        ensure_loaded();
        return m_error;
    }
    const std::string& version()
    {
        ensure_loaded();
        return m_version;
    }

private:
    void ensure_loaded()
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        if (m_tried)
            return;
        m_tried = true;
        try {
            const std::string lib = locate_library();
            const std::string dat = locate_dat();
            if (lib.empty()) {
                m_error = "Official Flashforge plugin (libFlashNetwork) not found. Pelagic must be built with it bundled.";
                return;
            }
            if (dat.empty()) {
                m_error = "FLASHNETWORK9.DAT not found next to the plugin (Resources/data).";
                return;
            }
            const fs::path log_dir = fs::path(data_dir()) / "FlashNetwork";
            boost::system::error_code ec;
            fs::create_directories(log_dir, ec);
            const std::string log_dir_s = log_dir.string();

            fnet_log_settings_t log{};
            log.fileDir     = log_dir_s.c_str();
            log.expireHours = 24 * 7;
            log.level       = std::getenv("PELAGIC_FNET_DEBUG") ? FNET_LOG_LEVEL_DEBUG : FNET_LOG_LEVEL_WARN;

            auto api = std::make_unique<fnet::FlashNetworkIntfc>(lib.c_str(), dat.c_str(), log);
            if (!api->isOk()) {
                m_error = "The Flashforge plugin was found at " + lib + " but is not a compatible 3.x library.";
                return;
            }
            m_version = S(api->getVersion());
            // FlashNetworkIntfc already called fnet_initlize (a second call is rejected with 4108)
            api->setUserAgent("Pelagic");
            m_api = std::move(api);
            BOOST_LOG_TRIVIAL(info) << "FlashforgePrinterAgent: plugin " << m_version << " loaded from " << lib;
        } catch (const std::exception& e) {
            m_error = std::string("Failed to load the Flashforge plugin: ") + e.what();
        }
        if (!m_error.empty())
            BOOST_LOG_TRIVIAL(error) << "FlashforgePrinterAgent: " << m_error;
    }

    static std::string locate_library()
    {
        if (const char* env = std::getenv("PELAGIC_FLASHNETWORK_LIB"))
            if (fs::exists(env))
                return env;
        const fs::path res(resources_dir());
#ifdef __APPLE__
        const fs::path candidates[] = {res / ".." / "MacOS" / "libFlashNetwork.dylib", res / ".." / "Frameworks" / "libFlashNetwork.dylib"};
#elif defined(_WIN32)
        const fs::path candidates[] = {res / ".." / "FlashNetwork.dll", res / "FlashNetwork.dll"};
#else
        const fs::path candidates[] = {res / ".." / "bin" / "libFlashNetwork.so", res / "libFlashNetwork.so"};
#endif
        for (const auto& c : candidates)
            if (fs::exists(c))
                return fs::canonical(c).string();
        return {};
    }

    static std::string locate_dat()
    {
        if (const char* env = std::getenv("PELAGIC_FLASHNETWORK_DAT"))
            if (fs::exists(env))
                return env;
        const fs::path p = fs::path(resources_dir()) / "data" / "FLASHNETWORK9.DAT";
        return fs::exists(p) ? p.string() : std::string();
    }

    std::mutex                               m_mutex;
    bool                                     m_tried = false;
    std::unique_ptr<fnet::FlashNetworkIntfc> m_api;
    std::string                              m_error, m_version;
};

std::string hex_pid(int pid)
{
    char buf[16];
    std::snprintf(buf, sizeof(buf), "0x%04X", pid);
    return buf;
}

int to_u8(double percent) { return std::clamp(static_cast<int>(std::lround(percent * 255.0 / 100.0)), 0, 255); }

} // namespace

// ------------------------------------------------------------------------------------------
// Construction
// ------------------------------------------------------------------------------------------
FlashforgePrinterAgent::FlashforgePrinterAgent(std::string log_dir) : m_log_dir(std::move(log_dir))
{
    m_cmd_thread = std::thread([this] { command_loop(); });
}

FlashforgePrinterAgent::~FlashforgePrinterAgent()
{
    m_discovering = false;
    stop_poll();
    {
        std::lock_guard<std::mutex> l(m_wake_mutex);
        m_push_now = true;
    }
    m_wake.notify_all();
    if (m_discovery_thread.joinable())
        m_discovery_thread.join();
    {
        std::lock_guard<std::mutex> l(m_cmd_mutex);
        m_cmd_stop = true;
    }
    m_cmd_cv.notify_all();
    if (m_cmd_thread.joinable())
        m_cmd_thread.join();
}

AgentInfo FlashforgePrinterAgent::get_agent_info_static()
{
    return AgentInfo{FLASHFORGE_PRINTER_AGENT_ID, "Flashforge (official plugin)", kAgentVersion,
                     "Flashforge printers through the official Flashforge network plugin"};
}

fnet::FlashNetworkIntfc* FlashforgePrinterAgent::plugin_api() { return Plugin::get().api(); }
bool        FlashforgePrinterAgent::plugin_available() { return Plugin::get().api() != nullptr; }
std::string FlashforgePrinterAgent::plugin_version() { return Plugin::get().version(); }
std::string FlashforgePrinterAgent::plugin_error() { return Plugin::get().error(); }

void FlashforgePrinterAgent::set_cloud_agent(std::shared_ptr<ICloudServiceAgent> cloud)
{
    std::lock_guard<std::mutex> l(m_mutex);
    m_cloud = cloud;
}

// ------------------------------------------------------------------------------------------
// Callback plumbing. Everything that reaches the UI must go through queue_on_main_fn.
// ------------------------------------------------------------------------------------------
#define FF_SETTER(NAME, TYPE, MEMBER)                      \
    int FlashforgePrinterAgent::NAME(TYPE fn)              \
    {                                                      \
        std::lock_guard<std::mutex> l(m_mutex);            \
        MEMBER = std::move(fn);                            \
        return BAMBU_NETWORK_SUCCESS;                      \
    }
FF_SETTER(set_on_ssdp_msg_fn, OnMsgArrivedFn, m_on_ssdp)
FF_SETTER(set_on_printer_connected_fn, OnPrinterConnectedFn, m_on_connected)
FF_SETTER(set_on_message_fn, OnMessageFn, m_on_message)
FF_SETTER(set_on_local_connect_fn, OnLocalConnectedFn, m_on_local_connect)
FF_SETTER(set_on_local_message_fn, OnMessageFn, m_on_local_message)
FF_SETTER(set_queue_on_main_fn, QueueOnMainFn, m_queue_main)
FF_SETTER(set_server_callback, OnServerErrFn, m_on_server_err)
#undef FF_SETTER

int FlashforgePrinterAgent::set_on_subscribe_failure_fn(GetSubscribeFailureFn) { return BAMBU_NETWORK_SUCCESS; }
int FlashforgePrinterAgent::set_on_user_message_fn(OnMessageFn) { return BAMBU_NETWORK_SUCCESS; }

std::string FlashforgePrinterAgent::get_user_selected_machine()
{
    std::lock_guard<std::mutex> l(m_mutex);
    return m_selected_machine;
}
int FlashforgePrinterAgent::set_user_selected_machine(std::string dev_id)
{
    std::lock_guard<std::mutex> l(m_mutex);
    m_selected_machine = std::move(dev_id);
    return BAMBU_NETWORK_SUCCESS;
}

int FlashforgePrinterAgent::send_message(std::string, std::string, int, int) { return BAMBU_NETWORK_SUCCESS; }

void FlashforgePrinterAgent::dispatch_message(const std::string& dev_id, const std::string& payload)
{
    OnMessageFn  fn;
    QueueOnMainFn q;
    {
        std::lock_guard<std::mutex> l(m_mutex);
        fn = m_on_local_message;
        q  = m_queue_main;
    }
    if (!fn)
        return;
    auto call = [fn, dev_id, payload]() { fn(dev_id, payload); };
    if (q)
        q(call);
    else
        call();
}

void FlashforgePrinterAgent::dispatch_connect(int state, const std::string& dev_id, const std::string& msg)
{
    OnLocalConnectedFn fn;
    QueueOnMainFn      q;
    {
        std::lock_guard<std::mutex> l(m_mutex);
        fn = m_on_local_connect;
        q  = m_queue_main;
    }
    if (!fn)
        return;
    auto call = [fn, state, dev_id, msg]() { fn(state, dev_id, msg); };
    if (q)
        q(call);
    else
        call();
}

void FlashforgePrinterAgent::dispatch_printer_connected(const std::string& dev_id)
{
    OnPrinterConnectedFn fn;
    QueueOnMainFn        q;
    {
        std::lock_guard<std::mutex> l(m_mutex);
        fn = m_on_connected;
        q  = m_queue_main;
    }
    if (!fn)
        return;
    auto call = [fn, dev_id]() { fn(dev_id); };
    if (q)
        q(call);
    else
        call();
}

// ------------------------------------------------------------------------------------------
// Discovery
// ------------------------------------------------------------------------------------------
void FlashforgePrinterAgent::announce_device(const std::string& serial, const std::string& name, const std::string& ip, unsigned short pid)
{
    OnMsgArrivedFn fn;
    QueueOnMainFn  q;
    {
        std::lock_guard<std::mutex> l(m_mutex);
        fn = m_on_ssdp;
        q  = m_queue_main;
    }
    if (!fn)
        return;
    json j;
    j["dev_name"]    = name.empty() ? serial : name;
    j["dev_id"]      = serial;
    j["dev_ip"]      = ip;
    j["dev_type"]    = "Flashforge " + hex_pid(pid);
    j["dev_signal"]  = "-50";
    j["connect_type"] = "lan";
    j["bind_state"]  = "free";
    j["sec_link"]    = "secure";
    j["ssdp_version"] = "v1";
    const std::string s = j.dump();
    auto call = [fn, s]() { fn(s); };
    if (q)
        q(call);
    else
        call();
}

bool FlashforgePrinterAgent::start_discovery(bool start, bool /*sending*/)
{
    if (!start) {
        m_discovering = false;
        return true;
    }
    if (!plugin_available())
        return false;
    if (m_discovering.exchange(true))
        return true;
    if (m_discovery_thread.joinable())
        m_discovery_thread.join();
    const int gen = m_generation.load();
    m_discovery_thread = std::thread([this, gen] { discovery_loop(gen); });
    return true;
}

void FlashforgePrinterAgent::discovery_loop(int)
{
    auto* api = Plugin::get().api();
    while (m_discovering && api) {
        fnet_lan_dev_info_t* infos = nullptr;
        int                  cnt   = 0;
        const int            rc    = api->getLanDevList(&infos, &cnt, 2500);
        if (rc == 0 && infos) {
            for (int i = 0; i < cnt; ++i) {
                const auto& d = infos[i];
                {
                    std::lock_guard<std::mutex> l(m_mutex);
                    m_discovered[d.ip] = d;
                }
                announce_device(d.serialNumber, d.name, d.ip, d.pid);
            }
        }
        if (infos)
            api->freeLanDevInfos(infos);
        for (int i = 0; i < 40 && m_discovering; ++i)
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }
}

int FlashforgePrinterAgent::bind_detect(std::string, std::string, detectResult&) { return BAMBU_NETWORK_ERR_CONNECT_FAILED; }

// ------------------------------------------------------------------------------------------
// Connection
// ------------------------------------------------------------------------------------------
FlashforgePrinterAgent::Conn FlashforgePrinterAgent::current_conn() const
{
    std::lock_guard<std::mutex> l(m_mutex);
    return m_conn;
}

bool FlashforgePrinterAgent::resolve_serial(Conn& c)
{
    // 1) dev_id is the serial when the device came from discovery or the add-by-IP dialog.
    static const std::regex ip_like(R"(^\d{1,3}(\.\d{1,3}){3}(:\d+)?$)");
    if (!c.dev_id.empty() && !std::regex_match(c.dev_id, ip_like)) {
        c.serial = c.dev_id;
        return true;
    }
    // 2) serial stored in the printer preset
    if (auto* bundle = GUI::wxGetApp().preset_bundle) {
        const auto& cfg = bundle->printers.get_edited_preset().config;
        if (cfg.has("flashforge_serial_number")) {
            const std::string sn = cfg.opt_string("flashforge_serial_number");
            if (!sn.empty()) {
                c.serial = sn;
                return true;
            }
        }
    }
    // 3) a recent discovery of the same IP
    {
        std::lock_guard<std::mutex> l(m_mutex);
        auto it = m_discovered.find(c.ip);
        if (it != m_discovered.end()) {
            c.serial = it->second.serialNumber;
            return true;
        }
    }
    // 4) ask the network now
    if (auto* api = Plugin::get().api()) {
        fnet_lan_dev_info_t* infos = nullptr;
        int                  cnt   = 0;
        if (api->getLanDevList(&infos, &cnt, 2500) == 0 && infos) {
            for (int i = 0; i < cnt; ++i)
                if (c.ip == infos[i].ip)
                    c.serial = infos[i].serialNumber;
            api->freeLanDevInfos(infos);
        }
    }
    return !c.serial.empty();
}

int FlashforgePrinterAgent::connect_printer(const PrinterConnectionParams& params)
{
    stop_poll();
    if (!plugin_available()) {
        BOOST_LOG_TRIVIAL(error) << "FlashforgePrinterAgent: " << plugin_error();
        return BAMBU_NETWORK_ERR_CONNECT_FAILED;
    }
    Conn c;
    c.dev_id = params.dev_id;
    c.ip     = params.host;
    c.port   = params.port.empty() ? kDefaultPort : static_cast<unsigned short>(std::atoi(params.port.c_str()));
    c.code   = (params.password == kNoCode) ? std::string() : params.password;
    // A dev_id of the form host:port carries the port
    if (const auto colon = c.ip.find(':'); colon != std::string::npos) {
        c.port = static_cast<unsigned short>(std::atoi(c.ip.c_str() + colon + 1));
        c.ip.resize(colon);
    }
    const int gen = ++m_generation;
    {
        std::lock_guard<std::mutex> l(m_mutex);
        m_conn      = c;
        m_connected = false;
        m_status    = FlashforgeStatus{};
    }
    // Connecting does network I/O: never on the GUI thread.
    m_poll_thread = std::thread([this, gen] { poll_loop(gen); });
    return BAMBU_NETWORK_SUCCESS;
}

int FlashforgePrinterAgent::disconnect_printer()
{
    stop_poll();
    std::lock_guard<std::mutex> l(m_mutex);
    m_connected = false;
    return BAMBU_NETWORK_SUCCESS;
}

void FlashforgePrinterAgent::stop_poll()
{
    ++m_generation;
    {
        std::lock_guard<std::mutex> l(m_wake_mutex);
        m_push_now = true;
    }
    m_wake.notify_all();
    if (m_poll_thread.joinable())
        m_poll_thread.join();
    cloud_teardown();
    m_wan_mode = false;
}

bool FlashforgePrinterAgent::is_connected() const
{
    std::lock_guard<std::mutex> l(m_mutex);
    return m_connected;
}
FlashforgeStatus FlashforgePrinterAgent::status() const
{
    std::lock_guard<std::mutex> l(m_mutex);
    return m_status;
}
std::string FlashforgePrinterAgent::serial() const
{
    std::lock_guard<std::mutex> l(m_mutex);
    return m_conn.serial;
}

FlashforgeStatus FlashforgePrinterAgent::convert_detail(const fnet_dev_detail_t& d)
{
    FlashforgeStatus s;
    s.valid         = true;
    s.pid           = d.pid;
    s.model_pid_hex = hex_pid(d.pid);
    s.name          = S(d.name);
    s.firmware      = S(d.firmwareVersion);
    s.ip            = S(d.ipAddr);
    s.mac           = S(d.macAddr);
    s.measure       = S(d.measure);
    s.nozzle_model  = S(d.nozzleModel);
    s.location      = S(d.location);
    s.status        = S(d.status);
    s.job_id        = S(d.jobId);
    s.file_name     = S(d.printFileName);
    s.thumb_url     = S(d.printFileThumbUrl);
    s.error_code    = S(d.errorCode);
    s.camera_url    = S(d.cameraStreamUrl);
    s.nozzle_count  = std::max(1, d.nozzleCnt);
    s.layer         = d.printLayer;
    s.target_layer  = d.targetPrintLayer;
    s.progress      = std::clamp(d.printProgress, 0.0, 1.0);
    s.nozzle        = d.rightTemp;
    s.nozzle_target = d.rightTargetTemp;
    s.left          = d.leftTemp;
    s.left_target   = d.leftTargetTemp;
    s.bed           = d.platTemp;
    s.bed_target    = d.platTargetTemp;
    s.chamber       = d.chamberTemp;
    s.chamber_target = d.chamberTargetTemp;
    s.fill_percent  = d.fillAmount;
    s.z_offset      = d.zAxisCompensation;
    s.speed_now     = d.currentPrintSpeed;
    s.speed_percent = d.printSpeedAdjust > 0 ? d.printSpeedAdjust : 100.0;
    s.print_seconds = d.printDuration;
    s.estimated_seconds = d.estimatedTime;
    s.est_len_mm    = d.estimatedRightLen + d.estimatedLeftLen;
    s.est_weight_g  = d.estimatedRightWeight + d.estimatedLeftWeight;
    s.fan_cooling   = d.coolingFanSpeed;
    s.fan_aux       = d.coolingFanLeftSpeed;
    s.fan_chamber   = d.chamberFanSpeed;
    s.tvoc          = d.tvoc;
    s.disk_free_gb  = d.remainingDiskSpace;
    s.total_print_minutes = d.cumulativePrintTime;
    s.total_filament_mm   = d.cumulativeFilament;
    s.auto_shutdown_minutes = d.autoShutdownTime;
    s.light_on          = is_open(d.lightStatus);
    s.door_open         = is_open(d.doorStatus);
    s.internal_fan_on   = is_open(d.internalFanStatus);
    s.external_fan_on   = is_open(d.externalFanStatus);
    s.clear_fan_on      = is_open(d.clearFanStatus);
    s.auto_shutdown     = is_open(d.autoShutdown);
    s.has_filament      = d.hasRightFilament == 1;
    s.filament_right    = S(d.rightFilamentType);
    s.filament_left     = S(d.leftFilamentType);
    s.has_station       = d.hasMatlStation == 1;
    if (s.has_station) {
        const auto& m   = d.matlStationInfo;
        s.station_slots = m.slotCnt;
        s.station_current = m.currentSlot;
        s.station_loading = m.currentLoadSlot;
        s.station_action  = m.stateAction;
        s.station_step    = m.stateStep;
        if (m.slotInfos && m.slotCnt > 0 && m.slotCnt <= 16)
            for (int i = 0; i < m.slotCnt; ++i) {
                FlashforgeStatus::Slot sl;
                sl.id       = m.slotInfos[i].slotId;
                sl.has      = m.slotInfos[i].hasFilament == 1;
                sl.material = S(m.slotInfos[i].materialName);
                sl.color    = S(m.slotInfos[i].materialColor);
                s.slots.push_back(std::move(sl));
            }
    }
    s.indep_action   = d.indepMatlInfo.stateAction;
    s.indep_step     = d.indepMatlInfo.stateStep;
    s.indep_material = S(d.indepMatlInfo.materialName);
    s.indep_color    = S(d.indepMatlInfo.materialColor);
    return s;
}

json FlashforgePrinterAgent::build_push_status(const FlashforgeStatus& st, bool has_storage)
{
    json p;
    p["command"]     = "push_status";
    p["msg"]         = 0;
    p["sequence_id"] = "0";

    // Flashforge states -> the Bambu-style states the Device tab knows. PREPARE/SLICING are avoided on purpose.
    std::string gs = "IDLE";
    int         stage = 0;
    if (st.status == "printing") gs = "RUNNING";
    else if (st.status == "heating") { gs = "RUNNING"; stage = 7; }
    else if (st.status == "calibrate_doing") { gs = "RUNNING"; stage = 1; }
    else if (st.status == "pause" || st.status == "pausing") gs = "PAUSE";
    else if (st.status == "completed") gs = "FINISH";
    else if (st.status == "error") gs = "FAILED";
    p["gcode_state"]    = gs;
    p["mc_print_stage"] = stage;
    p["mc_percent"]     = static_cast<int>(std::lround(st.progress * 100.0));
    p["mc_remaining_time"] = std::max(0, static_cast<int>(std::lround((st.estimated_seconds - st.print_seconds) / 60.0)));
    p["mc_print_error_code"] = 0;
    p["print_error"]    = 0;

    std::string name = st.file_name;
    for (const char* ext : {".gcode.3mf", ".3mf", ".gcode"})
        if (boost::algorithm::iends_with(name, ext)) {
            name.resize(name.size() - std::strlen(ext));
            break;
        }
    p["subtask_name"] = name;
    p["gcode_file"]   = st.file_name;
    p["layer_num"]    = st.layer;
    p["total_layer_num"] = st.target_layer;

    p["nozzle_temper"]        = st.nozzle;
    p["nozzle_target_temper"] = st.nozzle_target;
    p["bed_temper"]           = st.bed;
    p["bed_target_temper"]    = st.bed_target;
    p["chamber_temper"]       = st.chamber;
    p["ctt"]                  = st.chamber_target;
    p["support_chamber"]      = st.cap_chamber_temp || st.chamber > 0;
    p["support_chamber_temp_display"] = st.cap_chamber_temp || st.chamber > 0;
    p["nozzle_temp_range"]    = {20, 300};
    p["bed_temp_range"]       = {0, 120};

    p["fan_gear"] = static_cast<std::uint32_t>(to_u8(st.fan_cooling)) | (static_cast<std::uint32_t>(to_u8(st.fan_aux)) << 8) |
                    (static_cast<std::uint32_t>(to_u8(st.fan_chamber)) << 16);
    p["spd_lvl"]  = 2;
    p["spd_mag"]  = static_cast<int>(std::lround(st.speed_percent));

    json light;
    light["node"] = "chamber_light";
    light["mode"] = st.light_on ? "on" : "off";
    p["lights_report"] = json::array({light});

    p["sdcard"] = has_storage;
    int home_flag = (has_storage ? DevStorage::HAS_SDCARD_NORMAL : DevStorage::NO_SDCARD) << 8;
    p["home_flag"] = home_flag;
    p["support_send_to_sd"] = true;
    p["wifi_signal"] = "-50dBm";
    if (!st.error_code.empty() && st.error_code != "0")
        p["flashforge_error_code"] = st.error_code;

    json root;
    root["print"] = p;
    return root;
}

void FlashforgePrinterAgent::poll_loop(int generation)
{
    auto* api = Plugin::get().api();
    if (!api)
        return;

    Conn c = current_conn();
    if (!resolve_serial(c)) {
        BOOST_LOG_TRIVIAL(error) << "FlashforgePrinterAgent: cannot find the serial number of " << c.ip;
        dispatch_connect(ConnectStatusFailed, c.dev_id, "1");
        return;
    }
    {
        std::lock_guard<std::mutex> l(m_mutex);
        if (generation != m_generation.load())
            return;
        m_conn.serial = c.serial;
    }

    int  failures  = 0;
    bool announced = false;
    while (generation == m_generation.load()) {
        fnet_dev_detail_t* detail = nullptr;
        const int          rc     = api->getLanDevDetail(c.ip.c_str(), c.port, c.serial.c_str(), c.code.c_str(), &detail, kTimeoutShort);
        if (generation != m_generation.load()) {
            if (detail)
                api->freeDevDetail(detail);
            return;
        }
        if (rc == 0 && detail) {
#ifdef __APPLE__
            // ABI guard: the struct layout was verified for plugin 3.6.0 (608 bytes). A different plugin build that
            // allocates a smaller block would make us read past it, so refuse instead of guessing.
            if (malloc_size(detail) < sizeof(fnet_dev_detail_t)) {
                BOOST_LOG_TRIVIAL(error) << "FlashforgePrinterAgent: unexpected detail layout from plugin " << Plugin::get().version();
                api->freeDevDetail(detail);
                dispatch_connect(ConnectStatusFailed, c.dev_id, "1");
                return;
            }
#endif
            FlashforgeStatus st = convert_detail(*detail);
            api->freeDevDetail(detail);
            failures = 0;
            {
                std::lock_guard<std::mutex> l(m_mutex);
                // capability flags are sticky from the first product query
                st.cap_chamber_temp = m_status.cap_chamber_temp;
                m_status    = st;
                m_connected = true;
            }
            if (!announced) {
                announced = true;
                dispatch_connect(ConnectStatusOk, c.dev_id, "0");
                dispatch_printer_connected(c.dev_id);
            }
            dispatch_message(c.dev_id, build_push_status(st, true).dump());
        } else {
            if (detail)
                api->freeDevDetail(detail);
            ++failures;
            BOOST_LOG_TRIVIAL(warning) << "FlashforgePrinterAgent: getLanDevDetail failed rc=" << rc << " (" << failures << ")";
            if (!announced && failures >= 2) {
                // Never connected: wrong access code or unreachable printer
                dispatch_connect(ConnectStatusFailed, c.dev_id, "5");
                return;
            }
            if (announced && failures == 3) {
                {
                    std::lock_guard<std::mutex> l(m_mutex);
                    m_connected = false;
                }
                dispatch_connect(ConnectStatusLost, c.dev_id, "0");
            }
        }
        std::unique_lock<std::mutex> lk(m_wake_mutex);
        m_wake.wait_for(lk, std::chrono::milliseconds(failures ? 3000 : 1500), [this, generation] {
            return m_push_now || generation != m_generation.load();
        });
        m_push_now = false;
    }
}

// ------------------------------------------------------------------------------------------
// Command queue: control calls are network round trips, keep them off the GUI thread.
// ------------------------------------------------------------------------------------------
void FlashforgePrinterAgent::post_task(std::function<void()> task)
{
    {
        std::lock_guard<std::mutex> l(m_cmd_mutex);
        m_cmd_queue.push_back(std::move(task));
    }
    m_cmd_cv.notify_one();
}

void FlashforgePrinterAgent::command_loop()
{
    for (;;) {
        std::function<void()> task;
        {
            std::unique_lock<std::mutex> lk(m_cmd_mutex);
            m_cmd_cv.wait(lk, [this] { return m_cmd_stop || !m_cmd_queue.empty(); });
            if (m_cmd_stop && m_cmd_queue.empty())
                return;
            task = std::move(m_cmd_queue.front());
            m_cmd_queue.pop_front();
        }
        try {
            task();
        } catch (const std::exception& e) {
            BOOST_LOG_TRIVIAL(error) << "FlashforgePrinterAgent: command failed: " << e.what();
        }
        {
            std::lock_guard<std::mutex> l(m_wake_mutex);
            m_push_now = true;
        }
        m_wake.notify_all();
    }
}

// ------------------------------------------------------------------------------------------
// Controls (blocking; the Device-tab entry points below wrap them in post_task)
// ------------------------------------------------------------------------------------------
#define FF_PREP()                                                      \
    auto* api = Plugin::get().api();                                   \
    const Conn c = current_conn();                                     \
    if (!api || !c.valid())                                            \
        return BAMBU_NETWORK_ERR_INVALID_HANDLE;                       \
    const char* ip   = c.ip.c_str();                                   \
    const char* sn   = c.serial.c_str();                               \
    const char* code = c.code.c_str();                                 \
    (void) ip; (void) sn; (void) code;
#define FF_RET(rc) return (rc) == 0 ? BAMBU_NETWORK_SUCCESS : BAMBU_NETWORK_ERR_CONNECT_FAILED
// Same control, LAN or cloud: T = FNET_CONN_WRITE_*, D = the struct pointer the cloud message carries.
#define FF_CTRL(T, D, LAN) \
    if (c.cloud)           \
        return cloud_send((T), (D)); \
    FF_RET(LAN)

int FlashforgePrinterAgent::set_temperatures(double bed, double nozzle, double chamber)
{
    FF_PREP();
    const FlashforgeStatus st = status();
    fnet_temp_ctrl_t t{};
    t.platformTemp = bed >= 0 ? bed : st.bed_target;
    t.rightTemp    = nozzle >= 0 ? nozzle : st.nozzle_target;
    t.leftTemp     = st.left_target;
    t.chamberTemp  = chamber >= 0 ? chamber : st.chamber_target;
    t.nozzlesTemp  = nullptr;
    t.nozzlesCnt   = 0;
    FF_CTRL(FNET_CONN_WRITE_TEMP_CTRL, &t, api->ctrlLanDevTemp(ip, c.port, sn, code, &t, kTimeoutShort));
}

int FlashforgePrinterAgent::set_light(bool on)
{
    FF_PREP();
    fnet_light_ctrl_t l{on ? "open" : "close"};
    FF_CTRL(FNET_CONN_WRITE_LIGHT_CTRL, &l, api->ctrlLanDevLight(ip, c.port, sn, code, &l, kTimeoutShort));
}

int FlashforgePrinterAgent::set_air_filter(int internal_fan, int external_fan)
{
    FF_PREP();
    const FlashforgeStatus st = status();
    const bool in  = internal_fan < 0 ? st.internal_fan_on : internal_fan > 0;
    const bool out = external_fan < 0 ? st.external_fan_on : external_fan > 0;
    fnet_air_filter_ctrl_t a{in ? "open" : "close", out ? "open" : "close"};
    FF_CTRL(FNET_CONN_WRITE_AIR_FILTER_CTRL, &a, api->ctrlLanDevAirFilter(ip, c.port, sn, code, &a, kTimeoutShort));
}

int FlashforgePrinterAgent::set_clear_fan(bool on)
{
    FF_PREP();
    fnet_clear_fan_ctrl_t f{on ? "open" : "close"};
    FF_CTRL(FNET_CONN_WRITE_CLEAR_FAN_CTRL, &f, api->ctrlLanDevClearFan(ip, c.port, sn, code, &f, kTimeoutShort));
}

int FlashforgePrinterAgent::set_print_adjust(bool has_z, double z_offset, double speed_percent, double fan_cooling, double fan_aux, double fan_chamber)
{
    FF_PREP();
    const FlashforgeStatus st = status();
    fnet_print_ctrl_t p{};
    p.zAxisCompensation   = has_z ? z_offset : st.z_offset;
    p.printSpeedAdjust    = speed_percent >= 0 ? speed_percent : st.speed_percent;
    p.coolingFanSpeed     = fan_cooling >= 0 ? fan_cooling : st.fan_cooling;
    p.coolingFanLeftSpeed = fan_aux >= 0 ? fan_aux : st.fan_aux;
    p.chamberFanSpeed     = fan_chamber >= 0 ? fan_chamber : st.fan_chamber;
    FF_CTRL(FNET_CONN_WRITE_PRINT_CTRL, &p, api->ctrlLanDevPrint(ip, c.port, sn, code, &p, kTimeoutShort));
}

int FlashforgePrinterAgent::job_action(const std::string& action)
{
    FF_PREP();
    const std::string job = status().job_id;
    fnet_job_ctrl_t   j{job.c_str(), action.c_str()};
    FF_CTRL(FNET_CONN_WRITE_JOB_CTRL, &j, api->ctrlLanDevJob(ip, c.port, sn, code, &j, kTimeoutShort));
}

int FlashforgePrinterAgent::clear_platform()
{
    FF_PREP();
    fnet_state_ctrl_t s{"setClearPlatform"};
    FF_CTRL(FNET_CONN_WRITE_STATE_CTRL, &s, api->ctrlLanDevState(ip, c.port, sn, code, &s, kTimeoutShort));
}

int FlashforgePrinterAgent::clear_error()
{
    FF_PREP();
    const std::string err = status().error_code;
    fnet_error_code_ctrl_t e{"clearErrorCode", err.c_str()};
    FF_CTRL(FNET_CONN_WRITE_ERROR_CODE_CTRL, &e, api->ctrlLanDevErrorCode(ip, c.port, sn, code, &e, kTimeoutShort));
}

int FlashforgePrinterAgent::plate_detect(bool continue_print)
{
    FF_PREP();
    fnet_plate_detect_ctrl_t d{continue_print ? "continue" : "stop"};
    FF_CTRL(FNET_CONN_WRITE_PLATE_DETECT_CTRL, &d, api->ctrlLanDevPlateDetect(ip, c.port, sn, code, &d, kTimeoutShort));
}

int FlashforgePrinterAgent::first_layer_detect(bool continue_print)
{
    FF_PREP();
    fnet_first_layer_detect_ctrl_t d{continue_print ? "continue" : "stop"};
    FF_CTRL(FNET_CONN_WRITE_FIRST_LAYER_DETECT_CTRL, &d, api->ctrlLanDevFirstLayerDetect(ip, c.port, sn, code, &d, kTimeoutShort));
}

int FlashforgePrinterAgent::move_axis(const std::string& axis, double delta_mm)
{
    FF_PREP();
    std::string a = boost::algorithm::to_lower_copy(axis);
    fnet_move_ctrl_t m{a.c_str(), delta_mm};
    FF_CTRL(FNET_CONN_WRITE_MOVE_CTRL, &m, api->ctrlLanDevMove(ip, c.port, sn, code, &m, kTimeoutShort));
}

int FlashforgePrinterAgent::extrude(double delta_mm)
{
    FF_PREP();
    fnet_extrude_ctrl_t e{"e", delta_mm};
    FF_CTRL(FNET_CONN_WRITE_EXTRUDE_CTRL, &e, api->ctrlLanDevExtrude(ip, c.port, sn, code, &e, kTimeoutShort));
}

int FlashforgePrinterAgent::home_all()
{
    FF_PREP();
    FF_CTRL(FNET_CONN_WRITE_HOMING_CTRL, nullptr, api->ctrlLanDevHoming(ip, c.port, sn, code, kTimeoutShort));
}

int FlashforgePrinterAgent::camera_stream(bool open)
{
    FF_PREP();
    if (c.cloud) {
        fnet_camera_stream_ctrl_t cs{open ? "open" : "close"};
        return cloud_send(FNET_CONN_WRITE_CAMERA_STREAM_CTRL, &cs);
    }
    return BAMBU_NETWORK_SUCCESS; // LAN: the address in the detail is enough
}

int FlashforgePrinterAgent::station_load(int slot, bool unload)
{
    FF_PREP();
    fnet_matl_station_ctrl_t m{slot, unload ? 1 : 0};
    FF_CTRL(FNET_CONN_WRITE_MATL_STATION_CTRL, &m, api->ctrlLanDevMatlStation(ip, c.port, sn, code, &m, kTimeoutShort));
}

int FlashforgePrinterAgent::station_configure(int slot, const std::string& material, const std::string& color)
{
    FF_PREP();
    fnet_matl_station_config_t m{slot, material.c_str(), color.c_str()};
    FF_CTRL(FNET_CONN_WRITE_MATL_STATION_CONFIG, &m, api->configLanDevMatlStation(ip, c.port, sn, code, &m, kTimeoutShort));
}

int FlashforgePrinterAgent::indep_load(bool unload)
{
    FF_PREP();
    fnet_indep_matl_ctrl_t m{unload ? 1 : 0};
    FF_CTRL(FNET_CONN_WRITE_INDEP_MATL_CTRL, &m, api->ctrlLanDevIndepMatl(ip, c.port, sn, code, &m, kTimeoutShort));
}

int FlashforgePrinterAgent::indep_configure(const std::string& material, const std::string& color)
{
    FF_PREP();
    fnet_indep_matl_config_t m{material.c_str(), color.c_str()};
    FF_CTRL(FNET_CONN_WRITE_INDEP_MATL_CONFIG, &m, api->configLanDevIndepMatl(ip, c.port, sn, code, &m, kTimeoutShort));
}

int FlashforgePrinterAgent::list_files(std::vector<FlashforgeFileInfo>& out)
{
    FF_PREP();
    fnet_gcode_data_t* list = nullptr;
    int                cnt  = 0;
    int rc = 0;
    if (c.cloud) {
        std::string access, cid, dev;
        if (!FlashforgeAccount::get().access_token(access, cid).empty())
            return BAMBU_NETWORK_ERR_CONNECT_FAILED;
        {
            std::lock_guard<std::mutex> l(m_mqtt_mutex);
            dev = m_wan_dev_id;
        }
        rc = api->getWanDevGcodeList(cid.c_str(), access.c_str(), dev.c_str(), &list, &cnt, kTimeoutLong);
    } else {
        rc = api->getLanDevGcodeList(ip, c.port, sn, code, &list, &cnt, kTimeoutLong);
    }
    if (rc != 0)
        return BAMBU_NETWORK_ERR_CONNECT_FAILED;
    for (int i = 0; list && i < cnt; ++i) {
        FlashforgeFileInfo f;
        f.name         = S(list[i].fileName);
        f.thumb_url    = S(list[i].thumbUrl);
        f.seconds      = list[i].printingTime;
        f.weight_g     = list[i].totalFilamentWeight;
        f.uses_station = list[i].useMatlStation == 1;
        for (int t = 0; list[i].gcodeToolDatas && t < list[i].gcodeToolCnt && t < 16; ++t) {
            const auto& td = list[i].gcodeToolDatas[t];
            f.tools.push_back({td.toolId, td.slotId, S(td.materialName), S(td.materialColor), td.filemanetWeight});
        }
        out.push_back(std::move(f));
    }
    if (list)
        api->freeGcodeList(list, cnt);
    return BAMBU_NETWORK_SUCCESS;
}

int FlashforgePrinterAgent::file_thumbnail(const std::string& file_name, std::string& png_bytes)
{
    FF_PREP();
    if (c.cloud)
        return BAMBU_NETWORK_ERR_CONNECT_FAILED; // cloud thumbnails are URLs, not served over this call
    fnet_file_data_t* fd = nullptr;
    const int         rc = api->getLanDevGcodeThumb(ip, c.port, sn, code, file_name.c_str(), &fd, kTimeoutLong);
    if (rc != 0 || !fd)
        return BAMBU_NETWORK_ERR_CONNECT_FAILED;
    png_bytes.assign(fd->data, fd->data + fd->size);
    api->freeFileData(fd);
    return BAMBU_NETWORK_SUCCESS;
}

int FlashforgePrinterAgent::start_stored_file(const std::string& file_name, const StartOptions& opt)
{
    FF_PREP();
    std::vector<std::string>             colors; // keep c_str() valid
    std::vector<fnet_material_mapping_t> maps;
    colors.reserve(opt.tool_to_slot.size() * 3);
    for (auto [tool, slot] : opt.tool_to_slot) {
        colors.push_back({});
        colors.push_back({});
        colors.push_back({});
        maps.push_back({tool, slot, colors[colors.size() - 3].c_str(), colors[colors.size() - 2].c_str(), colors[colors.size() - 1].c_str()});
    }
    fnet_local_job_data_t j{};
    j.jobId   = "";
    j.thumbUrl = "";
    j.fileName = file_name.c_str();
    j.printNow = 1;
    j.levelingBeforePrint  = opt.leveling;
    j.flowCalibration      = opt.flow_cali;
    j.firstLayerInspection = opt.first_layer_inspection;
    j.timeLapseVideo       = opt.timelapse;
    j.useMatlStation       = opt.use_station;
    j.gcodeToolCnt         = static_cast<int>(maps.size());
    j.materialMappings     = maps.empty() ? nullptr : maps.data();
    FF_CTRL(FNET_CONN_WRITE_START_JOB, &j, api->lanDevStartJob(ip, c.port, sn, code, &j, kTimeoutLong));
}

// ------------------------------------------------------------------------------------------
// Cloud (MQTT) transport: the same account Flash Studio uses; no LAN access code involved.
// ------------------------------------------------------------------------------------------
namespace {
long long steady_ms() { return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count(); }
}

void FlashforgePrinterAgent::cloud_read_cb(fnet_conn_read_data_t* rd, void* self) { static_cast<FlashforgePrinterAgent*>(self)->on_cloud_read(rd); }
void FlashforgePrinterAgent::cloud_status_cb(fnet_conn_status_t status, void*)
{
    BOOST_LOG_TRIVIAL(info) << "FlashforgePrinterAgent: cloud link " << (status == FNET_CONN_STATUS_CONNECTED ? "connected" : "disconnected");
}
int FlashforgePrinterAgent::cloud_update_cb(const char** client_id, void* self)
{
    auto* a   = static_cast<FlashforgePrinterAgent*>(self);
    auto* api = Plugin::get().api();
    if (!api)
        return 1;
    std::string cid;
    {
        std::lock_guard<std::mutex> l(a->m_mqtt_mutex);
        cid = a->m_wan_client_id;
    }
    *client_id = api->allocString(cid.c_str(), static_cast<int>(cid.size()));
    return *client_id ? 0 : 1;
}

// The read-type numbers of plugin 3.6.0 differ from the public 3.0.0 header (new entries were inserted: update notify,
// slicer sync, ...). Values found by disassembling ConnDataProc::str2ReadData / getDevStatus / getSyncLoginInfo.
namespace {
constexpr int kReadDeviceDetail36 = 9;
}

void FlashforgePrinterAgent::on_cloud_read(fnet_conn_read_data_t* rd)
{
    auto* api = Plugin::get().api();
    if (!api || !rd)
        return;
    const int type = static_cast<int>(rd->type);
    if (type != kReadDeviceDetail36) {
        // Other message kinds (sync, notifications, keep-alive) carry structures whose layout we do not rely on.
        return;
    }
    const std::string topic = rd->topic ? rd->topic : "";
    if (rd->topic)
        api->freeString(rd->topic);
    auto* detail = static_cast<fnet_dev_detail_t*>(rd->data);
    if (!detail)
        return;
    std::string want, dev;
    {
        std::lock_guard<std::mutex> l(m_mqtt_mutex);
        want = m_wan_topic;
        dev  = m_wan_dev_id;
    }
#ifdef __APPLE__
    if (malloc_size(detail) < sizeof(fnet_dev_detail_t)) {
        api->freeDevDetail(detail);
        return;
    }
#endif
    const bool mine = m_wan_mode && ((!want.empty() && topic == want) || (detail->devId && dev == detail->devId));
    if (!mine) {
        api->freeDevDetail(detail);
        return;
    }
    FlashforgeStatus st = convert_detail(*detail);
    api->freeDevDetail(detail);
    m_wan_last_detail = steady_ms();
    {
        static std::string last_cam;
        if (st.camera_url != last_cam) {
            last_cam = st.camera_url;
            const auto p = st.camera_url.find('?');
            BOOST_LOG_TRIVIAL(info) << "FlashforgePrinterAgent: camera address now " << (st.camera_url.empty() ? "(none)" : st.camera_url.substr(0, p));
        }
    }
    {
        std::lock_guard<std::mutex> l(m_mutex);
        st.cap_chamber_temp = m_status.cap_chamber_temp;
        m_status            = st;
        m_connected         = true;
    }
    if (!m_wan_announced.exchange(true)) {
        dispatch_connect(ConnectStatusOk, dev, "0");
        dispatch_printer_connected(dev);
    }
    dispatch_message(dev, build_push_status(st, true).dump());
}

int FlashforgePrinterAgent::cloud_send(fnet_conn_write_data_type_t type, const void* data)
{
    auto* api = Plugin::get().api();
    std::lock_guard<std::mutex> l(m_mqtt_mutex);
    if (!api || !m_mqtt)
        return BAMBU_NETWORK_ERR_INVALID_HANDLE;
    fnet_conn_write_data_t w{};
    w.type = type; w.data = data; w.topic = m_wan_topic.c_str(); w.qos = 1;
    return api->connectionSend(m_mqtt, &w) == 0 ? BAMBU_NETWORK_SUCCESS : BAMBU_NETWORK_ERR_CONNECT_FAILED;
}

void FlashforgePrinterAgent::cloud_teardown()
{
    auto* api = Plugin::get().api();
    std::lock_guard<std::mutex> l(m_mqtt_mutex);
    if (m_mqtt && api) {
        api->connectionStop(m_mqtt);
        api->freeConnection(m_mqtt);
    }
    m_mqtt = nullptr;
}

int FlashforgePrinterAgent::connect_cloud(const CloudTarget& t)
{
    if (!plugin_available() || t.dev_id.empty() || t.topic.empty())
        return BAMBU_NETWORK_ERR_CONNECT_FAILED;
    stop_poll();
    Conn c;
    c.dev_id = t.dev_id;
    c.serial = t.serial;
    c.cloud  = true;
    const int gen = ++m_generation;
    {
        std::lock_guard<std::mutex> l(m_mutex);
        m_conn      = c;
        m_connected = false;
        m_status    = FlashforgeStatus{};
    }
    {
        std::lock_guard<std::mutex> l(m_mqtt_mutex);
        m_wan_topic  = t.topic;
        m_wan_dev_id = t.dev_id;
        m_wan_name   = t.name;
    }
    m_wan_announced   = false;
    m_wan_last_detail = 0;
    m_wan_mode        = true;
    m_poll_thread     = std::thread([this, gen] { cloud_loop(gen); });
    return BAMBU_NETWORK_SUCCESS;
}

void FlashforgePrinterAgent::cloud_loop(int generation)
{
    auto*       api = Plugin::get().api();
    std::string dev, topic;
    {
        std::lock_guard<std::mutex> l(m_mqtt_mutex);
        dev   = m_wan_dev_id;
        topic = m_wan_topic;
    }
    auto fail = [&](const char* why) {
        BOOST_LOG_TRIVIAL(error) << "FlashforgePrinterAgent: cloud connect failed: " << why;
        dispatch_connect(ConnectStatusFailed, dev, "5");
    };
    if (!api)
        return;
    std::string access, cid;
    if (const std::string err = FlashforgeAccount::get().access_token(access, cid); !err.empty() || cid.empty())
        return fail("no account session");
    {
        std::lock_guard<std::mutex> l(m_mqtt_mutex);
        m_wan_client_id = cid;
    }
    fnet_mqtt_config_t* cfg = nullptr;
    if (api->getMqttConfig(cid.c_str(), access.c_str(), &cfg, kTimeoutLong) != 0 || !cfg)
        return fail("mqtt config");
    std::vector<std::string> topics;
    if (cfg->userTopic)
        topics.push_back(cfg->userTopic);
    for (int i = 0; i < cfg->commonTopicCnt; ++i)
        if (cfg->commonTopics && cfg->commonTopics[i])
            topics.push_back(cfg->commonTopics[i]);
    const std::string user_topic = cfg->userTopic ? cfg->userTopic : "";
    api->freeMqttConfig(cfg);
    if (generation != m_generation.load())
        return;

    fnet_conn_settings_t st{};
    st.clientId           = cid.c_str();
    st.statusCallback     = &FlashforgePrinterAgent::cloud_status_cb;
    st.statusCallbackData = this;
    st.updateCallback     = &FlashforgePrinterAgent::cloud_update_cb;
    st.updateCallbackData = this;
    st.readCallback       = &FlashforgePrinterAgent::cloud_read_cb;
    st.readCallbackData   = this;
    void* conn            = nullptr;
    if (api->createConnection(&conn, &st) != 0 || !conn)
        return fail("create connection");
    {
        std::lock_guard<std::mutex> l(m_mqtt_mutex);
        m_mqtt = conn;
    }
    auto subscribe = [&](const std::vector<std::string>& ts) {
        std::vector<const char*> p;
        for (auto& x : ts)
            p.push_back(x.c_str());
        fnet_conn_subscribe_data_t sd{p.data(), static_cast<int>(p.size())};
        for (int i = 0; i < 3 && generation == m_generation.load(); ++i) {
            std::lock_guard<std::mutex> l(m_mqtt_mutex);
            const int rc = m_mqtt ? api->connectionSubscribe(m_mqtt, &sd) : -99;
            BOOST_LOG_TRIVIAL(info) << "FlashforgePrinterAgent: cloud subscribe " << ts.size() << " topic(s) (" << ts.front() << ") rc=" << rc;
            if (rc == 0)
                return true;
        }
        return false;
    };
    auto send_to = [&](fnet_conn_write_data_type_t type, const void* data, const std::string& tp) {
        std::lock_guard<std::mutex> l(m_mqtt_mutex);
        if (!m_mqtt)
            return false;
        fnet_conn_write_data_t w{};
        w.type = type; w.data = data; w.topic = tp.c_str(); w.qos = 1;
        const int rc = api->connectionSend(m_mqtt, &w);
        BOOST_LOG_TRIVIAL(info) << "FlashforgePrinterAgent: cloud send type=" << static_cast<int>(type) << " topic=" << tp << " rc=" << rc;
        return rc == 0;
    };
    if (!topics.empty())
        subscribe(topics);
    if (!user_topic.empty())
        send_to(FNET_CONN_WRITE_SYNC_LOGIN, cid.c_str(), user_topic);
    subscribe({topic});

    const long long t0 = steady_ms();
    while (generation == m_generation.load()) {
        send_to(FNET_CONN_WRITE_UPDATE_DETAIL, nullptr, topic);
        std::unique_lock<std::mutex> lk(m_wake_mutex);
        m_wake.wait_for(lk, std::chrono::milliseconds(4000), [this, generation] { return generation != m_generation.load(); });
        if (generation != m_generation.load())
            break;
        const long long last = m_wan_last_detail.load();
        if (!m_wan_announced && steady_ms() - t0 > 25000) {
            fail("no answer from the printer (offline?)");
            return;
        }
        if (m_wan_announced && last && steady_ms() - last > 30000) {
            {
                std::lock_guard<std::mutex> l(m_mutex);
                m_connected = false;
            }
            dispatch_connect(ConnectStatusLost, dev, "0");
            m_wan_last_detail = 0;
        }
    }
}

// ------------------------------------------------------------------------------------------
// Device-tab entry points
// ------------------------------------------------------------------------------------------
int FlashforgePrinterAgent::command_go_home(std::string, bool, bool, int, bool)
{
    post_task([this] { home_all(); });
    return BAMBU_NETWORK_SUCCESS;
}
int FlashforgePrinterAgent::command_set_bed(std::string, int temp, bool, int, bool)
{
    post_task([this, temp] { set_temperatures(temp, -1, -1); });
    return BAMBU_NETWORK_SUCCESS;
}
int FlashforgePrinterAgent::command_set_nozzle(std::string, int temp, int, bool)
{
    post_task([this, temp] { set_temperatures(-1, temp, -1); });
    return BAMBU_NETWORK_SUCCESS;
}
int FlashforgePrinterAgent::command_axis_control(std::string, std::string axis, double unit, double input_val, int, bool, bool, int, bool)
{
    const double value = unit * input_val;
    // NOTE: sign convention for Z is untested on real hardware; the Pelagic machine panel drives Z itself.
    if (axis == "E" || axis == "e")
        post_task([this, value] { extrude(value); });
    else
        post_task([this, axis, value] { move_axis(axis, value); });
    return BAMBU_NETWORK_SUCCESS;
}

int FlashforgePrinterAgent::send_message_to_printer(std::string, std::string json_str, int, int)
{
    json j = json::parse(json_str, nullptr, false);
    if (j.is_discarded() || !j.is_object())
        return BAMBU_NETWORK_SUCCESS;

    if (j.contains("pushing")) { // pushall: answer with a fresh status right away
        {
            std::lock_guard<std::mutex> l(m_wake_mutex);
            m_push_now = true;
        }
        m_wake.notify_all();
        return BAMBU_NETWORK_SUCCESS;
    }
    if (j.contains("info") || (j.contains("system") && j["system"].value("command", "") != "ledctrl"))
        return BAMBU_NETWORK_SUCCESS; // get_version, get_access_code...: nothing to answer

    if (j.contains("system")) { // ledctrl
        const auto&       s    = j["system"];
        const std::string mode = s.value("led_mode", "off");
        post_task([this, mode] { set_light(mode == "on"); });
        return BAMBU_NETWORK_SUCCESS;
    }

    if (!j.contains("print"))
        return ORCA_NETWORK_ERR_CMD_NOT_SUPPORTED;
    const auto&       pr  = j["print"];
    const std::string cmd = pr.value("command", "");

    if (cmd == "pause")  { post_task([this] { job_action("pause"); });    return BAMBU_NETWORK_SUCCESS; }
    if (cmd == "resume") { post_task([this] { job_action("continue"); }); return BAMBU_NETWORK_SUCCESS; }
    if (cmd == "stop")   { post_task([this] { job_action("cancel"); });   return BAMBU_NETWORK_SUCCESS; }
    if (cmd == "print_speed") {
        static const double levels[] = {50, 100, 124, 166};
        int                 lvl      = 2;
        try { lvl = std::stoi(pr.value("param", "2")); } catch (...) {}
        const double pct = levels[std::clamp(lvl, 1, 4) - 1];
        post_task([this, pct] { set_print_adjust(false, 0, pct, -1, -1, -1); });
        return BAMBU_NETWORK_SUCCESS;
    }
    if (cmd == "set_ctt") {
        const double v = pr.value("ctt_val", 0.0);
        post_task([this, v] { set_temperatures(-1, -1, v); });
        return BAMBU_NETWORK_SUCCESS;
    }
    if (cmd == "gcode_line") { // only the few G-code lines the stock UI emits have an equivalent
        const std::string line = pr.value("param", "");
        std::smatch       m;
        auto              num = [&](const char* re, double& out) {
            std::regex r(re);
            if (std::regex_search(line, m, r)) { out = std::stod(m[1].str()); return true; }
            return false;
        };
        double v = 0;
        if (boost::algorithm::starts_with(line, "M104") && num(R"(S(\d+(\.\d+)?))", v)) { post_task([this, v] { set_temperatures(-1, v, -1); }); return BAMBU_NETWORK_SUCCESS; }
        if (boost::algorithm::starts_with(line, "M140") && num(R"(S(\d+(\.\d+)?))", v)) { post_task([this, v] { set_temperatures(v, -1, -1); }); return BAMBU_NETWORK_SUCCESS; }
        if (boost::algorithm::starts_with(line, "M141") && num(R"(S(\d+(\.\d+)?))", v)) { post_task([this, v] { set_temperatures(-1, -1, v); }); return BAMBU_NETWORK_SUCCESS; }
        if (boost::algorithm::starts_with(line, "M106") && num(R"(S(\d+(\.\d+)?))", v)) {
            double p = 1;
            num(R"(P(\d+))", p);
            const double pct = v * 100.0 / 255.0;
            post_task([this, p, pct] {
                if (p == 2) set_print_adjust(false, 0, -1, -1, pct, -1);
                else if (p == 3) set_print_adjust(false, 0, -1, -1, -1, pct);
                else set_print_adjust(false, 0, -1, pct, -1, -1);
            });
            return BAMBU_NETWORK_SUCCESS;
        }
        return ORCA_NETWORK_ERR_CMD_NOT_SUPPORTED;
    }
    return ORCA_NETWORK_ERR_CMD_NOT_SUPPORTED;
}

CameraStreamMode FlashforgePrinterAgent::get_camera_stream_mode() const
{
    std::lock_guard<std::mutex> l(m_mutex);
    return m_status.camera_url.empty() ? CameraStreamMode::none : CameraStreamMode::http;
}
std::string FlashforgePrinterAgent::get_camera_url() const
{
    std::lock_guard<std::mutex> l(m_mutex);
    return m_status.camera_url;
}

// ------------------------------------------------------------------------------------------
// Printing: the plugin takes the sliced .3mf that Orca already produced (SaveStrategy::WithGcode).
// ------------------------------------------------------------------------------------------
namespace {
struct SendCtx
{
    OnUpdateStatusFn* update;
    WasCancelledFn*   cancel;
    int               last_pct = -1;
};
int send_progress_cb(long long now, long long total, void* data)
{
    auto* ctx = static_cast<SendCtx*>(data);
    if (total > 0 && ctx->update && *ctx->update) {
        const int pct = static_cast<int>(now * 100 / total);
        if (pct != ctx->last_pct) {
            ctx->last_pct = pct;
            (*ctx->update)(PrintingStageUpload, pct, "");
        }
    }
    return (ctx->cancel && *ctx->cancel && (*ctx->cancel)()) ? 1 : 0;
}
} // namespace

int FlashforgePrinterAgent::send_file(PrintParams& params, bool print_now, OnUpdateStatusFn update_fn, WasCancelledFn cancel_fn)
{
    FF_PREP();
    if (!fs::exists(params.filename))
        return BAMBU_NETWORK_ERR_FILE_NOT_EXIST;
    if (update_fn)
        update_fn(PrintingStageCreate, 0, "");

    std::string dst = !params.task_name.empty() ? params.task_name : params.project_name;
    if (dst.empty())
        dst = fs::path(params.filename).stem().string();
    for (char& ch : dst)
        if (std::strchr("/\\:*?\"<>|", ch))
            ch = '_';
    if (!boost::algorithm::iends_with(dst, ".3mf"))
        dst += ".3mf";

    // Filament mapping. Orca's ams_mapping is a JSON array with one slot index (0-based, -1 = none) per filament.
    // The Flashforge material station numbers its slots from 1; slot 0 means "unmapped".
    const FlashforgeStatus st = status();
    std::vector<std::string>             strs;
    std::vector<fnet_material_mapping_t> maps;
    bool use_station = false;
    if (st.has_station && !params.ams_mapping.empty()) {
        json m = json::parse(params.ams_mapping, nullptr, false);
        if (m.is_array()) {
            auto* bundle = GUI::wxGetApp().preset_bundle;
            strs.reserve(m.size() * 3);
            for (size_t tool = 0; tool < m.size(); ++tool) {
                if (!m[tool].is_number_integer() || m[tool].get<int>() < 0)
                    continue;
                const int slot = m[tool].get<int>() + 1;
                std::string tool_color, material = "PLA", slot_color;
                if (bundle) {
                    const auto& cfg = bundle->project_config;
                    if (tool < cfg.option<ConfigOptionStrings>("filament_colour")->values.size())
                        tool_color = cfg.opt_string("filament_colour", static_cast<unsigned>(tool));
                    if (tool < cfg.option<ConfigOptionStrings>("filament_type")->values.size())
                        material = cfg.opt_string("filament_type", static_cast<unsigned>(tool));
                }
                for (const auto& sl : st.slots)
                    if (sl.id == slot)
                        slot_color = sl.color;
                strs.push_back(material);
                strs.push_back(tool_color);
                strs.push_back(slot_color);
                maps.push_back({static_cast<int>(tool), slot, strs[strs.size() - 3].c_str(), strs[strs.size() - 2].c_str(),
                                strs[strs.size() - 1].c_str()});
                use_station = true;
            }
        }
    }

    fnet_send_gcode_data_t d{};
    d.gcodeFilePath        = params.filename.c_str();
    d.thumbFilePath        = "";
    d.gcodeDstName         = dst.c_str();
    d.printNow             = print_now;
    d.levelingBeforePrint  = params.task_bed_leveling;
    d.flowCalibration      = params.task_flow_cali;
    d.firstLayerInspection = params.task_layer_inspect;
    d.timeLapseVideo       = params.task_record_timelapse;
    d.useMatlStation       = use_station;
    d.gcodeToolCnt         = static_cast<int>(maps.size());
    d.materialMappings     = maps.empty() ? nullptr : maps.data();
    SendCtx ctx{&update_fn, &cancel_fn};
    d.callback     = &send_progress_cb;
    d.callbackData = &ctx;

    if (c.cloud) {
        // Pelagic: send through the Flashforge account (no LAN access code): upload the file to the cloud storage,
        // then add a job for this printer that points at it.
        std::string access, cid, dev;
        if (!FlashforgeAccount::get().access_token(access, cid).empty())
            return BAMBU_NETWORK_ERR_CONNECT_FAILED;
        {
            std::lock_guard<std::mutex> l(m_mqtt_mutex);
            dev = m_wan_dev_id;
        }
        fnet_clound_gcode_data_t* up = nullptr;
        int crc = api->wanDevSendGcodeClound(cid.c_str(), access.c_str(), &d, &up, kTimeoutLong);
        if (cancel_fn && cancel_fn()) {
            if (up) api->freeCloundGcodeData(up);
            return BAMBU_NETWORK_ERR_CANCELED;
        }
        if (crc != 0 || !up) {
            BOOST_LOG_TRIVIAL(error) << "FlashforgePrinterAgent: cloud upload failed rc=" << crc;
            return BAMBU_NETWORK_ERR_CONNECT_FAILED;
        }
        // md5 + size of the file
        std::string md5hex;
        long long   fsize = 0;
        {
            std::ifstream in(params.filename, std::ios::binary);
            EVP_MD_CTX*   mc = EVP_MD_CTX_new();
            EVP_DigestInit_ex(mc, EVP_md5(), nullptr);
            char buf[65536];
            while (in.read(buf, sizeof(buf)) || in.gcount() > 0) {
                EVP_DigestUpdate(mc, buf, static_cast<size_t>(in.gcount()));
                fsize += in.gcount();
            }
            unsigned char dg[EVP_MAX_MD_SIZE];
            unsigned int  dl = 0;
            EVP_DigestFinal_ex(mc, dg, &dl);
            EVP_MD_CTX_free(mc);
            static const char* hx = "0123456789abcdef";
            for (unsigned i = 0; i < dl; ++i) { md5hex += hx[dg[i] >> 4]; md5hex += hx[dg[i] & 15]; }
        }
        auto nz = [](const char* x) { return x ? x : ""; };
        const std::string job_id = boost::uuids::to_string(boost::uuids::random_generator()());
        const char*       dev_ids[] = {dev.c_str()};
        const char*       sns[]     = {sn};
        const char*       jobs[]    = {job_id.c_str()};
        fnet_clound_job_data_t j{};
        j.devIds = dev_ids; j.devSerialNumbers = sns; j.jobIds = jobs; j.devCnt = 1;
        j.gcodeName = dst.c_str(); j.gcodeType = "3mf"; j.gcodeMd5 = md5hex.c_str(); j.gcodeSize = fsize;
        j.thumbName = ""; j.thumbType = "png"; j.thumbMd5 = ""; j.thumbSize = 0;
        j.bucketName = nz(up->bucketName); j.endpoint = nz(up->endpoint);
        j.gcodeStorageKey = nz(up->gcodeStorageKey); j.gcodeStorageUrl = nz(up->gcodeStorageUrl);
        j.thumbStorageKey = nz(up->thumbStorageKey); j.thumbStorageUrl = nz(up->thumbStorageUrl);
        j.printNow = print_now; j.levelingBeforePrint = params.task_bed_leveling; j.flowCalibration = params.task_flow_cali;
        j.firstLayerInspection = params.task_layer_inspect; j.timeLapseVideo = params.task_record_timelapse;
        j.useMatlStation = use_station; j.gcodeToolCnt = static_cast<int>(maps.size());
        j.materialMappings = maps.empty() ? nullptr : maps.data();
        fnet_add_clound_job_result_t* res = nullptr;
        int                           rn  = 0;
        crc = api->wanDevAddCloundJob(cid.c_str(), access.c_str(), &j, &res, &rn, kTimeoutLong);
        const bool ok = crc == 0 && rn > 0 && res && res[0].error == FNET_ADD_CLOUND_JOB_OK;
        const int  err = (res && rn > 0) ? static_cast<int>(res[0].error) : -1;
        if (res) api->freeAddCloudJobResults(res, rn);
        api->freeCloundGcodeData(up);
        if (!ok) {
            BOOST_LOG_TRIVIAL(error) << "FlashforgePrinterAgent: cloud job failed rc=" << crc << " error=" << err;
            return BAMBU_NETWORK_ERR_CONNECT_FAILED;
        }
        if (update_fn)
            update_fn(PrintingStageFinished, 100, "");
        if (print_now)
            GUI::wxGetApp().CallAfter([]() {
                if (GUI::wxGetApp().mainframe)
                    GUI::wxGetApp().mainframe->select_tab(TAB_ID_MONITOR);
            });
        return BAMBU_NETWORK_SUCCESS;
    }

    const int rc = api->lanDevSendGcode(ip, c.port, sn, code, &d, kTimeoutLong);
    if (cancel_fn && cancel_fn())
        return BAMBU_NETWORK_ERR_CANCELED;
    if (rc != 0) {
        BOOST_LOG_TRIVIAL(error) << "FlashforgePrinterAgent: lanDevSendGcode failed rc=" << rc;
        return BAMBU_NETWORK_ERR_CONNECT_FAILED;
    }
    if (update_fn)
        update_fn(PrintingStageFinished, 100, "");
    if (print_now) {
        // Pelagic: after sending a job, show this machine's control view (progress, temperatures, pause/cancel).
        GUI::wxGetApp().CallAfter([]() {
            if (GUI::wxGetApp().mainframe)
                GUI::wxGetApp().mainframe->select_tab(TAB_ID_MONITOR);
        });
    }
    return BAMBU_NETWORK_SUCCESS;
}

int FlashforgePrinterAgent::start_print(PrintParams p, OnUpdateStatusFn u, WasCancelledFn c, OnWaitFn)
{
    return send_file(p, true, u, c);
}
int FlashforgePrinterAgent::start_local_print_with_record(PrintParams p, OnUpdateStatusFn u, WasCancelledFn c, OnWaitFn)
{
    return send_file(p, true, u, c);
}
int FlashforgePrinterAgent::start_send_gcode_to_sdcard(PrintParams p, OnUpdateStatusFn u, WasCancelledFn c, OnWaitFn)
{
    return send_file(p, false, u, c);
}
int FlashforgePrinterAgent::start_local_print(PrintParams p, OnUpdateStatusFn u, WasCancelledFn c)
{
    return send_file(p, true, u, c);
}
int FlashforgePrinterAgent::start_sdcard_print(PrintParams p, OnUpdateStatusFn u, WasCancelledFn c)
{
    return send_file(p, false, u, c);
}

} // namespace Slic3r
