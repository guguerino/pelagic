#ifndef __FLASHFORGE_ACCOUNT_HPP__
#define __FLASHFORGE_ACCOUNT_HPP__

// Pelagic: Flashforge cloud account (the same account Flash Studio asks you to log in to).
//
// Everything here goes through the OFFICIAL Flashforge plugin (fnet_getTokenByPassword, fnet_getUserProfile,
// fnet_getWanDevList, ...). Pelagic never sees or talks to the Flashforge servers on its own and never
// stores the password: only the refresh token the plugin returns is kept, in the OS secret store
// (macOS Keychain) under the service "Pelagic/Flashforge".
//
// All methods that talk to the network block; call them from a worker thread. They return an empty string
// on success or a message for the user on failure.

#include <atomic>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace Slic3r {

struct FlashforgeCloudDevice
{
    std::string id, name, model, status, serial, topic, location;
};

struct FlashforgeProfile
{
    std::string uid, nickname, email;
};

class FlashforgeAccount
{
public:
    static FlashforgeAccount& get();

    bool              logged_in() const;
    FlashforgeProfile profile() const;
    std::string       last_user() const; // account name used last time (not secret)

    std::string login_password(const std::string& user, const std::string& password);
    std::string send_sms_code(const std::string& phone);
    std::string login_sms(const std::string& user, const std::string& code);
    // Tokens obtained by the Flashforge web login (Google/Apple/... via the VoxelShare page).
    std::string login_with_token(const std::string& access, const std::string& refresh, int expires_in);
    // Re-open the session from the refresh token kept in the secret store. "" = success.
    std::string restore();
    bool        has_saved_session() const;
    void        logout();

    // Access token (refreshed when close to expiry) and the client id the cloud calls must use. "" = success.
    std::string                        access_token(std::string& access, std::string& client_id);
    std::string                        refresh_devices();
    std::vector<FlashforgeCloudDevice> devices() const;

    // Bind a printer found on the LAN to the account (and tell the printer about it).
    std::string bind_lan_device(const std::string& ip, unsigned short port, const std::string& serial, unsigned short pid,
                                const std::string& name);
    std::string unbind_device(const std::string& dev_id);

    // Set by the UI: called (any thread) whenever the login state or the device list changes.
    void set_on_change(std::function<void()> fn);

    ~FlashforgeAccount();

private:
    FlashforgeAccount() = default;
    std::string open_session(const std::string& access, const std::string& refresh, int expires_in, const std::string& user);
    std::string ensure_token(std::string& access_out);
    void        keeper_loop();
    void        notify();

    mutable std::mutex        m_mutex;
    std::string               m_access, m_refresh, m_user, m_client_id;
    long long                 m_expires_at = 0; // unix seconds
    FlashforgeProfile         m_profile;
    std::vector<FlashforgeCloudDevice> m_devices;
    std::atomic<bool>         m_logged_in{false};
    std::atomic<bool>         m_stop{false};
    std::thread               m_keeper;
    std::function<void()>     m_on_change;
};

} // namespace Slic3r

#endif
