#ifndef __ANYCUBIC_CLOUD_HPP__
#define __ANYCUBIC_CLOUD_HPP__

// Pelagic: Anycubic Cloud account (EXPERIMENTAL).
//
// Anycubic publishes no API. This uses the web endpoints of cloud-universe.anycubic.com as documented by community
// integrations (hass-anycubic_cloud). The user signs in on Anycubic's own page inside a private web view; only the
// session token the page keeps is read and stored (encrypted). No password ever reaches Pelagic.
// The real-time MQTT channel of Anycubic needs a client certificate that ships inside Anycubic's own software; Pelagic does
// not extract or redistribute it, so status is polled over HTTPS every 30 s.
// Fields the community has not documented are read defensively: anything missing is shown as unknown, never invented.

#include <atomic>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace Slic3r {

struct AnycubicDevice
{
    std::string id, key, name, model, machine_type;
    bool        online = false, busy = false;
    bool        has_temps = false;
    double      nozzle = 0, nozzle_target = 0, bed = 0, bed_target = 0;
    std::string project_id; // the running job, needed to pause / resume / stop; empty when unknown
    int         progress = -1;
    std::string file;
};

class AnycubicCloud
{
public:
    static AnycubicCloud& get();

    bool        logged_in() const { return m_logged_in; }
    bool        session_expired() const { return m_expired; }
    bool        has_saved_session() const;
    std::string user() const;
    std::vector<AnycubicDevice> devices() const;

    std::string login_with_token(const std::string& token); // "" = success
    std::string restore();
    void        logout();
    std::string refresh_devices();
    // "pause" | "resume" | "cancel"
    std::string command(const std::string& printer_id, const std::string& project_id, const std::string& what);

private:
    AnycubicCloud() = default;
    ~AnycubicCloud();
    std::string request(const std::string& method, const std::string& path, const std::string& query, const std::string& body, std::string& out);
    void        start_poller();

    mutable std::mutex           m_mutex;
    std::string                  m_token, m_user;
    std::vector<AnycubicDevice>  m_devices;
    std::atomic<bool>            m_logged_in{false}, m_expired{false}, m_stop{false};
    std::thread                  m_poller;
};

} // namespace Slic3r

#endif
