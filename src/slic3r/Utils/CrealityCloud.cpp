#include "CrealityCloud.hpp"

#include "Http.hpp"
#include "libslic3r/Utils.hpp"

#include <boost/algorithm/string/predicate.hpp>
#include <boost/filesystem.hpp>
#include <boost/log/trivial.hpp>
#include <boost/uuid/uuid.hpp>
#include <boost/uuid/uuid_generators.hpp>
#include <boost/uuid/uuid_io.hpp>
#include <nlohmann/json.hpp>
#include <openssl/evp.h>
#include <openssl/rand.h>
#include <openssl/sha.h>
#include <wx/utils.h>

#include <chrono>
#include <unistd.h>
#include <cstring>
#include <fstream>

namespace Slic3r {
namespace {
using json = nlohmann::json;

struct Region
{
    const char *id_host, *api_host, *client_id;
};
Region region_of(const std::string& r)
{
    if (r == "china")
        return {"https://id.creality.cn", "https://api.crealitycloud.cn", "8ea5010984fa52a298f12110af8b05d0"};
    return {"https://id.creality.com", "https://api.crealitycloud.com", "f9c302ecc29c59a0a6e921ff39a073ca"};
}

// ---- session file: AES-256-GCM, mode 0600 (same scheme as the Flashforge session) -----------------------------------
std::string secret_path() { return (boost::filesystem::path(Slic3r::data_dir()) / "creality.session").string(); }

std::vector<unsigned char> secret_key()
{
    const std::string seed = "pelagic-creality:" + wxGetUserId().ToStdString() + ":" + Slic3r::data_dir();
    std::vector<unsigned char> k(SHA256_DIGEST_LENGTH);
    SHA256(reinterpret_cast<const unsigned char*>(seed.data()), seed.size(), k.data());
    return k;
}

bool secret_save(const std::string& plain)
{
    unsigned char iv[12];
    if (RAND_bytes(iv, sizeof(iv)) != 1) return false;
    const auto key = secret_key();
    std::string ct(plain.size(), '\0');
    unsigned char tag[16];
    int len = 0, total = 0;
    EVP_CIPHER_CTX* c = EVP_CIPHER_CTX_new();
    bool ok = c && EVP_EncryptInit_ex(c, EVP_aes_256_gcm(), nullptr, nullptr, nullptr) == 1 &&
              EVP_CIPHER_CTX_ctrl(c, EVP_CTRL_GCM_SET_IVLEN, 12, nullptr) == 1 && EVP_EncryptInit_ex(c, nullptr, nullptr, key.data(), iv) == 1 &&
              EVP_EncryptUpdate(c, reinterpret_cast<unsigned char*>(&ct[0]), &len, reinterpret_cast<const unsigned char*>(plain.data()), (int) plain.size()) == 1;
    total = len;
    ok = ok && EVP_EncryptFinal_ex(c, reinterpret_cast<unsigned char*>(&ct[0]) + total, &len) == 1 &&
         EVP_CIPHER_CTX_ctrl(c, EVP_CTRL_GCM_GET_TAG, 16, tag) == 1;
    if (c) EVP_CIPHER_CTX_free(c);
    if (!ok) return false;
    const std::string path = secret_path();
    {
        std::ofstream f(path, std::ios::binary | std::ios::trunc);
        if (!f) return false;
        f.write(reinterpret_cast<const char*>(iv), 12);
        f.write(reinterpret_cast<const char*>(tag), 16);
        f.write(ct.data(), (std::streamsize) ct.size());
    }
    boost::filesystem::permissions(path, boost::filesystem::owner_read | boost::filesystem::owner_write);
    return true;
}

bool secret_load(std::string& plain_out)
{
    std::ifstream f(secret_path(), std::ios::binary);
    if (!f) return false;
    std::string all((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    if (all.size() < 29) return false;
    unsigned char iv[12], tag[16];
    std::memcpy(iv, all.data(), 12);
    std::memcpy(tag, all.data() + 12, 16);
    const std::string ct = all.substr(28);
    const auto key = secret_key();
    std::string plain(ct.size(), '\0');
    int len = 0, total = 0;
    EVP_CIPHER_CTX* c = EVP_CIPHER_CTX_new();
    bool ok = c && EVP_DecryptInit_ex(c, EVP_aes_256_gcm(), nullptr, nullptr, nullptr) == 1 &&
              EVP_CIPHER_CTX_ctrl(c, EVP_CTRL_GCM_SET_IVLEN, 12, nullptr) == 1 && EVP_DecryptInit_ex(c, nullptr, nullptr, key.data(), iv) == 1 &&
              EVP_DecryptUpdate(c, reinterpret_cast<unsigned char*>(&plain[0]), &len, reinterpret_cast<const unsigned char*>(ct.data()), (int) ct.size()) == 1;
    total = len;
    ok = ok && EVP_CIPHER_CTX_ctrl(c, EVP_CTRL_GCM_SET_TAG, 16, tag) == 1 &&
         EVP_DecryptFinal_ex(c, reinterpret_cast<unsigned char*>(&plain[0]) + total, &len) == 1;
    if (c) EVP_CIPHER_CTX_free(c);
    if (!ok) return false;
    plain_out = plain;
    return true;
}

std::string uuid4() { return boost::uuids::to_string(boost::uuids::random_generator()()); }

std::string str_of(const json& j, const char* k)
{
    if (!j.is_object() || !j.contains(k)) return {};
    const auto& v = j[k];
    if (v.is_string()) return v.get<std::string>();
    if (v.is_number()) return std::to_string(v.get<long long>());
    return {};
}
double num_of(const json& j, const char* k)
{
    if (!j.is_object() || !j.contains(k)) return 0;
    const auto& v = j[k];
    if (v.is_number()) return v.get<double>();
    if (v.is_string()) { try { return std::stod(v.get<std::string>()); } catch (...) {} }
    return 0;
}
} // namespace

CrealityCloud& CrealityCloud::get()
{
    static CrealityCloud c;
    return c;
}

CrealityCloud::~CrealityCloud()
{
    m_stop = true;
    if (m_poller.joinable()) m_poller.join();
}

bool CrealityCloud::logged_in() const { return m_logged_in; }
std::string CrealityCloud::user() const { std::lock_guard<std::mutex> l(m_mutex); return m_account; }
bool CrealityCloud::has_saved_session() const { std::string s; return secret_load(s); }
std::vector<CrealityCloudDevice> CrealityCloud::devices() const { std::lock_guard<std::mutex> l(m_mutex); return m_devices; }
void CrealityCloud::set_on_change(std::function<void()> fn) { std::lock_guard<std::mutex> l(m_mutex); m_on_change = std::move(fn); }
void CrealityCloud::notify()
{
    std::function<void()> fn;
    { std::lock_guard<std::mutex> l(m_mutex); fn = m_on_change; }
    if (fn) fn();
}

std::string CrealityCloud::post(const std::string& host, const std::string& path, const std::string& body, bool auth, std::string& out)
{
    std::string token, uid;
    { std::lock_guard<std::mutex> l(m_mutex); token = m_token; uid = m_uid; }
    auto http = Http::post(host + path);
    http.header("Content-Type", "application/json")
        .header("__CXY_REQUESTID_", uuid4())
        .header("__CXY_OS_LANG_", "0")
        .header("__CXY_DUID_", "pelagic")
        .header("__CXY_BRAND_", "creality");
    if (auth) {
        http.header("__CXY_PLATFORM_", "2").header("__CXY_APP_ID_", "cxy-gen2").header("__CXY_APP_VER_", "7.3.28").header("__CXY_TOKEN_", token).header("__CXY_UID_", uid);
    } else {
        http.header("__CXY_PLATFORM_", "pc").header("__CXY_APP_ID_", "creality_account").header("__CXY_APP_VER_", "0.0.1");
    }
    std::string err;
    unsigned    status_code = 0;
    bool        ok          = false;
    http.set_post_body(body)
        .timeout_max(20)
        .on_complete([&](std::string b, unsigned st) { out = std::move(b); status_code = st; ok = true; })
        .on_error([&](std::string b, std::string e, unsigned st) { out = std::move(b); err = e; status_code = st; })
        .perform_sync();
    if (!ok)
        return "Não foi possível falar com a Creality Cloud. Verifique a internet e tente de novo.";
    if (status_code != 200)
        return "A Creality Cloud respondeu com erro (HTTP " + std::to_string(status_code) + ").";
    return {};
}

std::string CrealityCloud::login(const std::string& account, const std::string& password, const std::string& region)
{
    const Region r = region_of(region);
    json         body;
    body["type"]     = account.find('@') != std::string::npos ? 2 : 1;
    body["account"]  = account;
    body["password"] = password;
    body["clientId"] = r.client_id;
    std::string out;
    if (auto e = post(r.id_host, "/api/cxy/account/v2/loginV2", body.dump(), false, out); !e.empty())
        return e;
    json j = json::parse(out, nullptr, false);
    if (j.is_discarded() || !j.is_object())
        return "Resposta inesperada da Creality Cloud (o serviço pode ter mudado).";
    if (j.value("code", -1) != 0) {
        const std::string msg = str_of(j, "msg");
        return msg.empty() ? "Login recusado pela Creality Cloud. Confira e-mail e senha." : "Login recusado: " + msg;
    }
    const json res = j.contains("result") ? j["result"] : json::object();
    const std::string token = str_of(res, "token"), uid = str_of(res, "userId");
    if (token.empty() || uid.empty())
        return "A Creality Cloud não devolveu a sessão (o serviço pode ter mudado).";
    {
        std::lock_guard<std::mutex> l(m_mutex);
        m_token = token; m_uid = uid; m_account = account; m_region = region.empty() ? "global" : region;
    }
    m_expired   = false;
    m_logged_in = true;
    save_session();
    start_poller();
    const std::string e = refresh_devices();
    notify();
    return e;
}

void CrealityCloud::save_session() const
{
    json j;
    { std::lock_guard<std::mutex> l(m_mutex); j = {{"t", m_token}, {"u", m_uid}, {"a", m_account}, {"r", m_region}}; }
    secret_save(j.dump());
}

std::string CrealityCloud::restore()
{
    std::string plain;
    if (!secret_load(plain)) return "Sem sessão salva.";
    json j = json::parse(plain, nullptr, false);
    if (j.is_discarded() || !j.contains("t")) return "Sessão salva inválida.";
    {
        std::lock_guard<std::mutex> l(m_mutex);
        m_token = str_of(j, "t"); m_uid = str_of(j, "u"); m_account = str_of(j, "a"); m_region = str_of(j, "r");
    }
    m_expired   = false;
    m_logged_in = true;
    start_poller();
    const std::string e = refresh_devices();
    notify();
    return e;
}

void CrealityCloud::logout()
{
    m_logged_in = false;
    m_push_ok   = false;
    m_mqtt.disconnect();
    {
        std::lock_guard<std::mutex> l(m_mutex);
        m_token.clear(); m_uid.clear(); m_account.clear(); m_devices.clear();
    }
    boost::system::error_code ec;
    boost::filesystem::remove(secret_path(), ec);
    notify();
}

void CrealityCloud::start_poller()
{
    if (m_poller.joinable()) return;
    m_stop   = false;
    m_push_wait = 15; // open the live channel right away
    m_poller = std::thread([this] {
        int waited = 0;
        while (!m_stop) {
            std::this_thread::sleep_for(std::chrono::seconds(1));
            if (m_logged_in && !m_expired && !m_mqtt.connected() && ++m_push_wait >= 15) { // (re)open the live channel
                m_push_wait = 0;
                realtime_connect();
            }
            if (++waited < (m_push_ok ? 120 : 30)) continue; // with the live channel the list is only a safety net
            waited = 0;
            if (m_logged_in && !m_expired) refresh_devices();
        }
    });
}

std::string CrealityCloud::refresh_devices()
{
    if (!m_logged_in) return "Entre na conta Creality.";
    std::string region;
    { std::lock_guard<std::mutex> l(m_mutex); region = m_region; }
    const Region r = region_of(region);
    std::string  out;
    if (auto e = post(r.api_host, "/api/rest/print/cluster/devices/getDeviceList", R"({"page":1,"pageSize":50})", true, out); !e.empty())
        return e;
    json j = json::parse(out, nullptr, false);
    if (j.is_discarded() || !j.is_object())
        return "Resposta inesperada da Creality Cloud (o serviço pode ter mudado).";
    const int code = j.value("code", -1);
    if (code == 4 || code == 5) { // token expired: the password is not stored, so the user has to enter again
        m_expired = true;
        notify();
        return "A sessão da Creality expirou. Entre de novo.";
    }
    if (code != 0) return "A Creality Cloud recusou a consulta (código " + std::to_string(code) + ").";

    std::vector<CrealityCloudDevice> list;
    auto take = [&](const json& arr) {
        if (!arr.is_array()) return;
        for (const auto& d : arr) {
            CrealityCloudDevice x;
            x.name   = str_of(d, "deviceName");
            x.alias  = str_of(d, "aliasName");
            x.tb_id  = str_of(d, "tbId");
            x.model  = str_of(d, "model");
            if (x.model.empty() && d.contains("deviceType")) x.model = str_of(d["deviceType"], "name");
            x.nozzle = num_of(d, "nozzleTemp");
            x.bed    = num_of(d, "bedTemp");
            int connect = -1;
            if (d.contains("iotAttr") && d["iotAttr"].is_array()) {
                for (const auto& a : d["iotAttr"]) {
                    const std::string k = str_of(a, "key");
                    const double      v = num_of(a, "value");
                    if (k == "state") x.state = (int) v;
                    else if (k == "connect") connect = (int) v;
                    else if (k == "nozzleTemp2") x.nozzle_target = v;
                    else if (k == "bedTemp2") x.bed_target = v;
                    else if (k == "led_state") x.light = v == 1;
                }
            }
            x.online = num_of(d, "deviceState") == 1 && (connect < 0 || connect == 1);
            if ((x.state == 1 || x.state == 5) && d.contains("printInfo") && d["printInfo"].is_object()) {
                const auto& p = d["printInfo"];
                x.file         = str_of(p, "modelName");
                x.progress     = (int) num_of(p, "printProgress");
                x.left_seconds = (int) num_of(p, "printLeftTime");
                x.thumb        = str_of(p, "gcodeThumbnail");
            }
            if (!x.name.empty()) list.push_back(std::move(x));
        }
    };
    if (j.contains("result") && j["result"].is_object()) {
        const auto& res = j["result"];
        if (res.contains("ungroupedList")) take(res["ungroupedList"]);
        if (res.contains("groupList") && res["groupList"].is_array())
            for (const auto& g : res["groupList"]) {
                if (g.contains("list")) take(g["list"]);
                else if (g.contains("devices")) take(g["devices"]);
            }
    }
    {
        std::lock_guard<std::mutex> l(m_mutex);
        m_devices = std::move(list);
    }
    notify();
    if (m_mqtt.connected()) { // make sure the cloud pushes every printer of the account
        json dn = json::array();
        { std::lock_guard<std::mutex> l(m_mutex); for (auto& d : m_devices) dn.push_back(d.name); }
        if (!dn.empty())
            m_mqtt.publish("v1/devices/me/attributes/" + std::to_string(std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count()),
                           json{{"method", "set"}, {"params", {{"addMonitorDevice", {{"dn", dn}}}}}}.dump());
    }
    return {};
}

void CrealityCloud::realtime_connect()
{
    std::string token, uid, region;
    { std::lock_guard<std::mutex> l(m_mutex); token = m_token; uid = m_uid; region = m_region; }
    if (token.empty() || uid.empty()) return;
    const std::string host = region == "china" ? "mqtt.crealitycloud.cn" : "mqtt.crealitycloud.com";
    const std::string err  = m_mqtt.connect(
        host, 1883, "pelagic_" + std::to_string((long) getpid()), "pelagic_" + std::to_string((long) getpid()) + ":11:7.3.28", uid + ":" + token, 20,
        [this](const std::string& t, const std::string& p) { on_push(t, p); },
        [this] { m_push_ok = false; notify(); });
    if (!err.empty()) {
        m_push_ok = false;
        BOOST_LOG_TRIVIAL(info) << "CrealityCloud: live channel unavailable (" << err << ")";
        if (err == "bad_credentials" || err == "not_authorized") { m_expired = true; notify(); }
        return;
    }
    m_mqtt.subscribe("v1/devices/me/rpc/request/+");
    m_push_ok = true;
    BOOST_LOG_TRIVIAL(info) << "CrealityCloud: live channel up";
    refresh_devices(); // also registers the printers to monitor
}

void CrealityCloud::on_push(const std::string& topic, const std::string& payload)
{
    static const std::string prefix = "v1/devices/me/rpc/request/";
    if (topic.rfind(prefix, 0) != 0) return;
    m_mqtt.publish("v1/devices/me/rpc/response/" + topic.substr(prefix.size()), "{\"code\":0}");
    json j = json::parse(payload, nullptr, false);
    if (j.is_discarded() || !j.contains("params") || !j["params"].is_object() || !j["params"].contains("deviceIoTchanged")) return;
    const json& ch = j["params"]["deviceIoTchanged"];
    const std::string dn = str_of(ch, "dn");
    if (dn.empty()) return;
    auto value = [](json v) -> json { // ThingsBoard style: either a plain value or a list of {ts, value}
        if (v.is_array()) { if (v.empty()) return json(); v = v.back(); }
        if (v.is_object() && v.contains("value")) return v["value"];
        return v;
    };
    auto as_num = [](const json& v, double& out) {
        if (v.is_number()) { out = v.get<double>(); return true; }
        if (v.is_string()) { try { out = std::stod(v.get<std::string>()); return true; } catch (...) {} }
        return false;
    };
    bool changed = false;
    {
        std::lock_guard<std::mutex> l(m_mutex);
        for (auto& d : m_devices) {
            if (d.name != dn) continue;
            auto apply = [&](const json& group) {
                if (!group.is_object()) return;
                for (auto it = group.begin(); it != group.end(); ++it) {
                    const std::string k = it.key();
                    const json v = value(it.value());
                    double n = 0;
                    if (k == "state" && as_num(v, n)) { d.state = (int) n; changed = true; }
                    else if (k == "nozzleTemp" && as_num(v, n)) { d.nozzle = n; changed = true; }
                    else if ((k == "bedTemp" || k == "bedTemp0") && as_num(v, n)) { d.bed = n; changed = true; }
                    else if (k == "nozzleTemp2" && as_num(v, n)) { d.nozzle_target = n; changed = true; }
                    else if (k == "bedTemp2" && as_num(v, n)) { d.bed_target = n; changed = true; }
                    else if (k == "printProgress" && as_num(v, n)) { d.progress = (int) n; changed = true; }
                    else if (k == "printLeftTime" && as_num(v, n)) { d.left_seconds = (int) n; changed = true; }
                    else if (k == "printFileName" && v.is_string()) { d.file = v.get<std::string>(); changed = true; }
                    else if ((k == "lightSw" || k == "led_state") && as_num(v, n)) { d.light = n == 1; changed = true; }
                    else if (k == "deviceState" && as_num(v, n)) { d.online = n == 1; changed = true; }
                    else if (k == "connect" && as_num(v, n)) { d.online = n == 1; changed = true; }
                }
            };
            if (ch.contains("timeseries")) apply(ch["timeseries"]);
            if (ch.contains("attributes")) apply(ch["attributes"]);
            break;
        }
    }
    if (changed) notify();
}

std::string CrealityCloud::command(const std::string& tb_id, const std::string& what)
{
    if (!m_logged_in) return "Entre na conta Creality.";
    if (tb_id.empty()) return "Esta impressora não aceita comandos pela nuvem.";
    json params;
    if (what == "pause") params = {{"pause", 1}};
    else if (what == "resume") params = {{"pause", 0}};
    else if (what == "cancel") params = {{"stop", 1}};
    else if (what == "light_on") params = {{"lightSw", 1}};
    else if (what == "light_off") params = {{"lightSw", 0}};
    else return "Comando desconhecido.";
    std::string region;
    { std::lock_guard<std::mutex> l(m_mutex); region = m_region; }
    json body = {{"method", "set"}, {"params", params}};
    std::string out;
    if (auto e = post(region_of(region).api_host, "/api/rest/iotrouter/rpc/twoway/" + tb_id, body.dump(), true, out); !e.empty())
        return e;
    json j = json::parse(out, nullptr, false);
    if (j.is_discarded() || !j.is_object()) return "Resposta inesperada da Creality Cloud.";
    if (j.value("code", -1) != 0) {
        const std::string msg = str_of(j, "msg");
        return msg.empty() ? "A Creality Cloud recusou o comando." : "A Creality Cloud recusou o comando: " + msg;
    }
    std::thread([this] { std::this_thread::sleep_for(std::chrono::seconds(2)); refresh_devices(); }).detach();
    return {};
}

} // namespace Slic3r
