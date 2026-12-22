#ifndef __CREALITY_CLOUD_HPP__
#define __CREALITY_CLOUD_HPP__

// Pelagic: Creality Cloud account (the account of the Creality Cloud app / website).
//
// Unofficial: Creality publishes no API, so this talks to the same endpoints the Creality Cloud website uses
// (documented by community integrations, e.g. ha-creality-cloud). They may change without notice, so every failure is
// turned into a message for the user and nothing is assumed to exist. The password is only sent to Creality at login
// and is never stored; the session token is kept encrypted in the app data folder. No token is ever logged.
//
// All methods that talk to the network block; call them from a worker thread. They return "" on success, otherwise a
// message for the user.

#include "MqttLite.hpp"

#include <atomic>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace Slic3r {

struct CrealityCloudDevice
{
    std::string name;     // deviceName: the printer id
    std::string alias;    // aliasName: the name the user gave it
    std::string tb_id;    // needed for commands
    std::string model;
    std::string file;     // current job
    std::string thumb;
    int         state = 0; // 0 idle, 1 printing, 2 finished, 3 failed, 4 stopped, 5 paused
    bool        online = false;
    bool        light  = false;
    double      nozzle = 0, nozzle_target = 0, bed = 0, bed_target = 0;
    int         progress = 0;    // percent
    int         left_seconds = 0;

    bool        printing() const { return state == 1; }
    bool        paused() const { return state == 5; }
};

class CrealityCloud
{
public:
    static CrealityCloud& get();

    bool        logged_in() const;
    std::string user() const;
    bool        has_saved_session() const;
    bool        session_expired() const { return m_expired; }
    bool        realtime() const { return m_push_ok; } // true while the live MQTT channel is up
    std::vector<CrealityCloudDevice> devices() const;

    // region: "global" or "china". The account is the e-mail (or phone, China).
    std::string login(const std::string& account, const std::string& password, const std::string& region);
    // Session obtained on Creality's own sign-in page (Google, Apple, Facebook, X or e-mail): the page hands over the
    // same token + user id that login() would have got. The token is never logged.
    std::string login_with_token(const std::string& token, const std::string& uid, const std::string& region);
    std::string restore();
    void        logout();
    std::string refresh_devices();

    // Fixed commands the cloud accepts: "pause", "resume", "cancel", "light_on", "light_off".
    std::string command(const std::string& tb_id, const std::string& what);

    void set_on_change(std::function<void()> fn);

private:
    CrealityCloud() = default;
    ~CrealityCloud();
    std::string post(const std::string& host, const std::string& path, const std::string& body, bool auth, std::string& out);
    void        notify();
    void        start_poller();
    void        save_session() const;
    void        realtime_connect();   // MQTT push of the cloud (same broker/protocol as the official Creality Print)
    void        on_push(const std::string& topic, const std::string& payload);

    mutable std::mutex           m_mutex;
    std::string                  m_token, m_uid, m_account, m_region = "global";
    std::vector<CrealityCloudDevice> m_devices;
    std::atomic<bool>            m_logged_in{false}, m_expired{false}, m_stop{false};
    std::thread                  m_poller;
    MqttLite                     m_mqtt;
    std::atomic<bool>            m_push_ok{false};
    std::atomic<int>             m_push_wait{0};
    std::function<void()>        m_on_change;
};

} // namespace Slic3r

#endif
