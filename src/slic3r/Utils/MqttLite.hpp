#ifndef __MQTT_LITE_HPP__
#define __MQTT_LITE_HPP__

// Pelagic: a small MQTT 3.1.1 client over plain TCP (CONNECT, SUBSCRIBE, PUBLISH QoS 0, PINGREQ, incoming PUBLISH).
// Written for the Creality Cloud broker, which only listens on tcp/1883 (no TLS) - the same transport the official
// Creality Print uses. Not a general MQTT library. Thread model: one reader thread + one keep-alive thread.

#include <atomic>
#include <condition_variable>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>

namespace Slic3r {

class MqttLite
{
public:
    using MessageFn = std::function<void(const std::string& topic, const std::string& payload)>;
    using LostFn    = std::function<void()>;

    MqttLite();
    ~MqttLite();

    // Returns "" on success, else a short technical reason ("connect_failed", "bad_credentials", "not_authorized", ...).
    std::string connect(const std::string& host, int port, const std::string& client_id, const std::string& user, const std::string& pass,
                        int keepalive_s, MessageFn on_message, LostFn on_lost);
    bool        subscribe(const std::string& filter);
    bool        publish(const std::string& topic, const std::string& payload);
    void        disconnect();
    bool        connected() const { return m_connected; }

private:
    struct Impl;
    bool send_packet(unsigned char first, const std::string& body);

    std::unique_ptr<Impl>   m_impl;
    std::atomic<bool>       m_connected{false}, m_stop{false};
    std::thread             m_reader, m_pinger;
    std::mutex              m_write_mutex, m_ping_mutex;
    std::condition_variable m_ping_cv;
    unsigned short          m_packet_id{1};
};

} // namespace Slic3r

#endif
