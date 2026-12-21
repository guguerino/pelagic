#include "MqttLite.hpp"

#include <boost/asio.hpp>
#include <boost/log/trivial.hpp>

#include <chrono>

namespace Slic3r {
namespace asio = boost::asio;
using tcp      = asio::ip::tcp;

struct MqttLite::Impl
{
    asio::io_context io;
    tcp::socket      sock{io};
};

namespace {
void put_u16(std::string& s, unsigned v)
{
    s.push_back(char((v >> 8) & 0xFF));
    s.push_back(char(v & 0xFF));
}
void put_str(std::string& s, const std::string& v)
{
    put_u16(s, (unsigned) v.size());
    s += v;
}
} // namespace

MqttLite::MqttLite() : m_impl(new Impl) {}
MqttLite::~MqttLite() { disconnect(); }

bool MqttLite::send_packet(unsigned char first, const std::string& body)
{
    std::string pkt;
    pkt.push_back((char) first);
    size_t n = body.size();
    do {
        unsigned char b = n % 128;
        n /= 128;
        if (n > 0) b |= 0x80;
        pkt.push_back((char) b);
    } while (n > 0);
    pkt += body;
    std::lock_guard<std::mutex> l(m_write_mutex);
    boost::system::error_code ec;
    asio::write(m_impl->sock, asio::buffer(pkt), ec);
    return !ec;
}

std::string MqttLite::connect(const std::string& host, int port, const std::string& client_id, const std::string& user, const std::string& pass,
                              int keepalive_s, MessageFn on_message, LostFn on_lost)
{
    disconnect();
    m_stop = false;
    boost::system::error_code ec;
    tcp::resolver             res(m_impl->io);
    auto                      eps = res.resolve(host, std::to_string(port), ec);
    if (ec) return "resolve_failed";
    asio::connect(m_impl->sock, eps, ec);
    if (ec) return "connect_failed";

    std::string body;
    put_str(body, "MQTT");
    body.push_back(4);                                          // 3.1.1
    body.push_back(char(0x80 | 0x40 | 0x02));                   // user, password, clean session
    put_u16(body, (unsigned) keepalive_s);
    put_str(body, client_id);
    put_str(body, user);
    put_str(body, pass);
    if (!send_packet(0x10, body)) { disconnect(); return "connect_failed"; }

    // CONNACK (4 bytes), with a timeout
    unsigned char ack[4] = {0};
    {
        std::atomic<bool> done{false};
        std::thread       guard([&] {
            for (int i = 0; i < 80 && !done; ++i) std::this_thread::sleep_for(std::chrono::milliseconds(100));
            if (!done) { boost::system::error_code e; m_impl->sock.close(e); }
        });
        asio::read(m_impl->sock, asio::buffer(ack, 4), ec);
        done = true;
        guard.join();
    }
    if (ec || ack[0] != 0x20) { disconnect(); return "connect_timeout"; }
    if (ack[3] != 0) {
        const int rc = ack[3];
        disconnect();
        return rc == 4 ? "bad_credentials" : (rc == 5 ? "not_authorized" : "refused_" + std::to_string(rc));
    }
    m_connected = true;

    m_reader = std::thread([this, on_message, on_lost] {
        boost::system::error_code e;
        auto                      read1 = [&](unsigned char& c) { asio::read(m_impl->sock, asio::buffer(&c, 1), e); return !e; };
        while (!m_stop) {
            unsigned char first = 0;
            if (!read1(first)) break;
            size_t len = 0, mult = 1;
            unsigned char b = 0;
            do {
                if (!read1(b)) { len = 0; break; }
                len += (b & 0x7F) * mult;
                mult *= 128;
            } while ((b & 0x80) && mult <= 128 * 128 * 128 * 128);
            if (e) break;
            if (len > (4u << 20)) break; // sanity: 4 MiB
            std::string body(len, '\0');
            if (len > 0) { asio::read(m_impl->sock, asio::buffer(&body[0], len), e); if (e) break; }
            if ((first >> 4) == 3 && len >= 2) { // PUBLISH
                const int qos = (first >> 1) & 3;
                size_t    p   = 0;
                const size_t tl = ((unsigned char) body[0] << 8) | (unsigned char) body[1];
                p = 2;
                if (p + tl > len) break;
                const std::string topic = body.substr(p, tl);
                p += tl;
                unsigned pid = 0;
                if (qos > 0) { if (p + 2 > len) break; pid = ((unsigned char) body[p] << 8) | (unsigned char) body[p + 1]; p += 2; }
                if (qos == 1) { std::string a; put_u16(a, pid); send_packet(0x40, a); }
                if (on_message) on_message(topic, body.substr(p));
            }
            // SUBACK / PINGRESP / others: nothing to do
        }
        const bool was = m_connected.exchange(false);
        if (was && !m_stop && on_lost) on_lost();
    });
    m_pinger = std::thread([this, keepalive_s] {
        std::unique_lock<std::mutex> l(m_ping_mutex);
        while (!m_stop) {
            if (m_ping_cv.wait_for(l, std::chrono::seconds(std::max(5, keepalive_s / 2)), [this] { return m_stop.load(); })) break;
            if (!send_packet(0xC0, std::string())) break;
        }
    });
    return {};
}

bool MqttLite::subscribe(const std::string& filter)
{
    std::string body;
    put_u16(body, m_packet_id++);
    put_str(body, filter);
    body.push_back(0); // QoS 0
    return send_packet(0x82, body);
}

bool MqttLite::publish(const std::string& topic, const std::string& payload)
{
    std::string body;
    put_str(body, topic);
    body += payload;
    return send_packet(0x30, body);
}

void MqttLite::disconnect()
{
    m_stop = true;
    if (m_connected.exchange(false)) send_packet(0xE0, std::string());
    {
        std::lock_guard<std::mutex> l(m_ping_mutex);
        m_ping_cv.notify_all();
    }
    boost::system::error_code ec;
    m_impl->sock.shutdown(tcp::socket::shutdown_both, ec);
    m_impl->sock.close(ec);
    if (m_reader.joinable() && m_reader.get_id() != std::this_thread::get_id()) m_reader.join();
    if (m_pinger.joinable() && m_pinger.get_id() != std::this_thread::get_id()) m_pinger.join();
}

} // namespace Slic3r
