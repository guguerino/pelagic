#ifndef __FLASHFORGE_PRINTER_AGENT_HPP__
#define __FLASHFORGE_PRINTER_AGENT_HPP__

// Pelagic: printer agent for Flashforge printers. It wraps the OFFICIAL Flashforge network plugin
// (libFlashNetwork, proprietary, loaded at runtime) behind Orca's IPrinterAgent, so the stock
// Device tab works and the Pelagic "Machine" panel can reach every control the plugin exposes.
//
// Status is polled (the LAN API is request/response) and translated into the Bambu-style
// push_status JSON that MachineObject understands, the same way the Moonraker agent does.

#include "IPrinterAgent.hpp"
#include "bambu_networking.hpp"
#include "flashforge/FlashNetworkIntfc.h"
#include <nlohmann/json.hpp>

#include <atomic>
#include <condition_variable>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace Slic3r {

// Plain-data copy of fnet_dev_detail_t (+ product capabilities); safe to hand to the UI thread.
struct FlashforgeStatus
{
    struct Slot
    {
        int         id       = 0;
        bool        has      = false;
        std::string material;
        std::string color; // "#RRGGBB"
    };

    bool        valid = false;
    std::string name, model_pid_hex, firmware, ip, mac, measure, nozzle_model, location;
    std::string status;      // ready, busy, calibrate_doing, error, heating, printing, pausing, pause, canceling, cancel, completed
    std::string job_id, file_name, thumb_url, error_code, camera_url;
    int         pid = 0, nozzle_count = 1, layer = 0, target_layer = 0;
    double      progress = 0.0; // 0..1
    double      nozzle = 0, nozzle_target = 0, left = 0, left_target = 0, bed = 0, bed_target = 0, chamber = 0, chamber_target = 0;
    double      fill_percent = 0, z_offset = 0, speed_now = 0, speed_percent = 100;
    double      print_seconds = 0, estimated_seconds = 0, est_len_mm = 0, est_weight_g = 0;
    double      fan_cooling = 0, fan_aux = 0, fan_chamber = 0; // percent
    double      tvoc = 0, disk_free_gb = 0, total_print_minutes = 0, total_filament_mm = 0, auto_shutdown_minutes = 0;
    bool        light_on = false, door_open = false, internal_fan_on = false, external_fan_on = false, clear_fan_on = false;
    bool        auto_shutdown = false, has_filament = false;
    std::string filament_right, filament_left;
    // Material station (IFS) and independent spool
    bool              has_station = false;
    int               station_slots = 0, station_current = 0, station_loading = 0, station_action = 0, station_step = 0;
    std::vector<Slot> slots;
    int               indep_action = 0, indep_step = 0;
    std::string       indep_material, indep_color;
    // Capabilities (fnet_dev_product_t): 1 = available
    bool cap_nozzle_temp = true, cap_bed_temp = true, cap_chamber_temp = false, cap_light = true, cap_internal_fan = false,
         cap_external_fan = false, cap_camera = false, cap_move = true, cap_extrude = true;

    bool is_printing() const { return status == "printing" || status == "heating" || status == "pausing" || status == "pause" || status == "calibrate_doing"; }
    bool is_paused() const { return status == "pause" || status == "pausing"; }
};

struct FlashforgeFileInfo
{
    std::string name;
    std::string thumb_url;
    double      seconds = 0, weight_g = 0;
    bool        uses_station = false;
    struct Tool
    {
        int         tool_id = 0, slot_id = 0;
        std::string material, color;
        double      weight_g = 0;
    };
    std::vector<Tool> tools;
};

class FlashforgePrinterAgent final : public IPrinterAgent
{
public:
    explicit FlashforgePrinterAgent(std::string log_dir);
    ~FlashforgePrinterAgent() override;

    static AgentInfo get_agent_info_static();
    AgentInfo        get_agent_info() override { return get_agent_info_static(); }

    // ---- IPrinterAgent ------------------------------------------------------------------
    void        set_cloud_agent(std::shared_ptr<ICloudServiceAgent> cloud) override;
    int         send_message(std::string dev_id, std::string json_str, int qos, int flag) override;
    int         connect_printer(const PrinterConnectionParams& params) override;
    int         disconnect_printer() override;
    int         send_message_to_printer(std::string dev_id, std::string json_str, int qos, int flag) override;
    bool        start_discovery(bool start, bool sending) override;
    int         bind_detect(std::string dev_ip, std::string sec_link, detectResult& detect) override;
    int         set_server_callback(OnServerErrFn fn) override;
    std::string get_user_selected_machine() override;
    int         set_user_selected_machine(std::string dev_id) override;
    int         start_print(PrintParams params, OnUpdateStatusFn update_fn, WasCancelledFn cancel_fn, OnWaitFn wait_fn) override;
    int         start_local_print_with_record(PrintParams params, OnUpdateStatusFn update_fn, WasCancelledFn cancel_fn, OnWaitFn wait_fn) override;
    int         start_send_gcode_to_sdcard(PrintParams params, OnUpdateStatusFn update_fn, WasCancelledFn cancel_fn, OnWaitFn wait_fn) override;
    int         start_local_print(PrintParams params, OnUpdateStatusFn update_fn, WasCancelledFn cancel_fn) override;
    int         start_sdcard_print(PrintParams params, OnUpdateStatusFn update_fn, WasCancelledFn cancel_fn) override;
    int         set_on_ssdp_msg_fn(OnMsgArrivedFn fn) override;
    int         set_on_printer_connected_fn(OnPrinterConnectedFn fn) override;
    int         set_on_subscribe_failure_fn(GetSubscribeFailureFn fn) override;
    int         set_on_message_fn(OnMessageFn fn) override;
    int         set_on_user_message_fn(OnMessageFn fn) override;
    int         set_on_local_connect_fn(OnLocalConnectedFn fn) override;
    int         set_on_local_message_fn(OnMessageFn fn) override;
    int         set_queue_on_main_fn(QueueOnMainFn fn) override;

    bool requires_upload_check() const override { return false; }
    CameraStreamMode get_camera_stream_mode() const override;
    std::string      get_camera_url() const override;

    // Device-tab buttons that call the agent directly (must not block the GUI thread).
    int command_go_home(std::string dev_id, bool is_printing, bool supports_mqtt_homing, int sequence_id, bool lan_mode) override;
    int command_set_bed(std::string dev_id, int temp, bool supports_mqtt_bed_ctrl, int sequence_id, bool lan_mode) override;
    int command_set_nozzle(std::string dev_id, int temp, int sequence_id, bool lan_mode) override;
    int command_axis_control(std::string dev_id, std::string axis, double unit, double input_val, int speed, bool is_core_xy,
                             bool supports_mqtt_axis_control, int sequence_id, bool lan_mode) override;
    int command_auto_leveling(std::string, int, bool) override { return ORCA_NETWORK_ERR_CMD_NOT_SUPPORTED; }
    int command_xyz_abs(std::string, int, bool) override { return BAMBU_NETWORK_SUCCESS; }

    // ---- Pelagic machine panel API (all blocking: call from a worker thread) -------------
    // Plugin availability (the official plugin must be present; Pelagic refuses to build without it).
    static fnet::FlashNetworkIntfc* plugin_api(); // nullptr when the official plugin is missing
    static bool        plugin_available();
    static std::string plugin_version();
    static std::string plugin_error();

    bool             is_connected() const;
    FlashforgeStatus status() const;
    std::string      serial() const;

    // value < 0 means "keep the current target".
    int set_temperatures(double bed, double nozzle, double chamber);
    int set_light(bool on);
    int set_air_filter(int internal_fan /*-1 keep,0 off,1 on*/, int external_fan /*-1,0,1*/);
    int set_clear_fan(bool on);
    // value < 0 keeps the current value. Percent for speed/fans, mm for z offset (use NAN-safe: pass has_z).
    int set_print_adjust(bool has_z, double z_offset, double speed_percent, double fan_cooling, double fan_aux, double fan_chamber);
    int job_action(const std::string& action); // "pause" | "continue" | "cancel"
    int clear_platform();
    int clear_error();
    int plate_detect(bool continue_print);
    int first_layer_detect(bool continue_print);
    int move_axis(const std::string& axis /*x,y,z*/, double delta_mm);
    int extrude(double delta_mm);
    int home_all();
    int camera_stream(bool open); // asks the printer to start/stop publishing its camera stream (cloud mode)
    int station_load(int slot, bool unload);
    int station_configure(int slot, const std::string& material, const std::string& color);
    int indep_load(bool unload);
    int indep_configure(const std::string& material, const std::string& color);
    int list_files(std::vector<FlashforgeFileInfo>& out);
    int file_thumbnail(const std::string& file_name, std::string& png_bytes);
    struct StartOptions
    {
        bool leveling = true, flow_cali = false, first_layer_inspection = false, timelapse = false, use_station = false;
        std::vector<std::pair<int, int>> tool_to_slot; // (tool id, slot id)
    };
    int start_stored_file(const std::string& file_name, const StartOptions& opt);
    // Run work off the GUI thread, in order.
    void post_task(std::function<void()> task);

    // ---- Cloud (account) control: no LAN access code needed ----------------------------------
    struct CloudTarget
    {
        std::string dev_id, serial, topic, name;
    };
    // Returns at once; the connection is made on a worker thread and reported through is_connected().
    int  connect_cloud(const CloudTarget& target);
    bool is_cloud() const { return m_wan_mode.load(); }

private:
    struct Conn
    {
        std::string    ip, serial, code, dev_id;
        unsigned short port  = 8898;
        bool           cloud = false; // controlled through the Flashforge cloud (MQTT) instead of the LAN API
        bool           valid() const { return cloud ? !dev_id.empty() : (!ip.empty() && !serial.empty()); }
    };

    Conn current_conn() const;
    bool resolve_serial(Conn& c);
    void poll_loop(int generation);
    void discovery_loop(int generation);
    void command_loop();
    void stop_poll();
    void dispatch_message(const std::string& dev_id, const std::string& payload);
    void dispatch_connect(int state, const std::string& dev_id, const std::string& msg);
    void dispatch_printer_connected(const std::string& dev_id);
    void announce_device(const std::string& serial, const std::string& name, const std::string& ip, unsigned short pid);
    static nlohmann::json build_push_status(const FlashforgeStatus& st, bool printer_has_storage);
    static FlashforgeStatus convert_detail(const fnet_dev_detail_t& d);
    void cloud_loop(int generation);
    void cloud_teardown();
    int  cloud_send(fnet_conn_write_data_type_t type, const void* data);
    void on_cloud_read(fnet_conn_read_data_t* rd);
    static void cloud_read_cb(fnet_conn_read_data_t* rd, void* self);
    static void cloud_status_cb(fnet_conn_status_t status, void* self);
    static int  cloud_update_cb(const char** client_id, void* self);
    int send_file(PrintParams& params, bool print_now, OnUpdateStatusFn update_fn, WasCancelledFn cancel_fn);

    std::string m_log_dir;

    mutable std::mutex m_mutex; // protects everything below unless noted
    std::shared_ptr<ICloudServiceAgent> m_cloud;
    OnMsgArrivedFn                      m_on_ssdp;
    OnPrinterConnectedFn                m_on_connected;
    OnLocalConnectedFn                  m_on_local_connect;
    OnMessageFn                         m_on_local_message, m_on_message;
    OnServerErrFn                       m_on_server_err;
    QueueOnMainFn                       m_queue_main;
    std::string                         m_selected_machine;
    Conn                                m_conn;
    FlashforgeStatus                    m_status;
    bool                                m_connected = false;
    std::map<std::string, fnet_lan_dev_info_t> m_discovered; // by ip

    // cloud (MQTT) transport
    std::atomic<bool>       m_wan_mode{false};
    std::mutex              m_mqtt_mutex; // guards m_mqtt and the wan_* strings
    void*                   m_mqtt = nullptr;
    std::string             m_wan_client_id, m_wan_topic, m_wan_dev_id, m_wan_name;
    std::atomic<long long>  m_wan_last_detail{0}; // steady clock ms
    std::atomic<bool>       m_wan_announced{false};

    std::atomic<int>        m_generation{0};
    std::thread             m_poll_thread, m_discovery_thread;
    std::atomic<bool>       m_discovering{false};
    std::condition_variable m_wake;
    std::mutex              m_wake_mutex;
    bool                    m_push_now = false;

    std::thread                         m_cmd_thread;
    std::deque<std::function<void()>>   m_cmd_queue;
    std::condition_variable             m_cmd_cv;
    std::mutex                          m_cmd_mutex;
    bool                                m_cmd_stop = false;
};

} // namespace Slic3r

#endif // __FLASHFORGE_PRINTER_AGENT_HPP__
