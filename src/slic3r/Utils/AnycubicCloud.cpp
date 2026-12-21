#include "AnycubicCloud.hpp"

#include "Http.hpp"
#include "SessionStore.hpp"

#include <boost/log/trivial.hpp>
#include <nlohmann/json.hpp>
#include <openssl/evp.h>
#include <openssl/rand.h>

#include <chrono>
#include <cstdio>

namespace Slic3r {
namespace {
using json = nlohmann::json;

// Constants of Anycubic's public web client (documented by the community; they only identify the web page's requests).
const char* kBase    = "https://cloud-universe.anycubic.com/p/p/workbench/api";
const char* kAppId   = "f9b3528877c94d5c9c5af32245db46ef";
const char* kAppSec  = "0cf75926606049a3937f56b0373b99fb";
const char* kVersion = "1.0.0";

std::string md5_hex(const std::string& s)
{
    unsigned char d[EVP_MAX_MD_SIZE];
    unsigned int  n = 0;
    EVP_Digest(s.data(), s.size(), d, &n, EVP_md5(), nullptr);
    std::string out;
    char        h[3];
    for (unsigned i = 0; i < n; ++i) { std::snprintf(h, sizeof(h), "%02x", d[i]); out += h; }
    return out;
}

std::string nonce()
{
    unsigned char b[16];
    RAND_bytes(b, sizeof(b));
    char out[33];
    for (int i = 0; i < 16; ++i) std::snprintf(out + 2 * i, 3, "%02x", b[i]);
    return out;
}

std::string str_of(const json& j, const char* k)
{
    if (!j.is_object() || !j.contains(k)) return {};
    const auto& v = j[k];
    if (v.is_string()) return v.get<std::string>();
    if (v.is_number_integer()) return std::to_string(v.get<long long>());
    return {};
}
bool num_of(const json& j, const char* k, double& out)
{
    if (!j.is_object() || !j.contains(k)) return false;
    const auto& v = j[k];
    if (v.is_number()) { out = v.get<double>(); return true; }
    if (v.is_string()) { try { out = std::stod(v.get<std::string>()); return true; } catch (...) {} }
    return false;
}
} // namespace

AnycubicCloud& AnycubicCloud::get()
{
    static AnycubicCloud c;
    return c;
}

AnycubicCloud::~AnycubicCloud()
{
    m_stop = true;
    if (m_poller.joinable()) m_poller.join();
}

bool AnycubicCloud::has_saved_session() const { std::string s; return session_store::load("anycubic", s); }
std::string AnycubicCloud::user() const { std::lock_guard<std::mutex> l(m_mutex); return m_user; }
std::vector<AnycubicDevice> AnycubicCloud::devices() const { std::lock_guard<std::mutex> l(m_mutex); return m_devices; }

std::string AnycubicCloud::request(const std::string& method, const std::string& path, const std::string& query, const std::string& body, std::string& out)
{
    std::string token;
    { std::lock_guard<std::mutex> l(m_mutex); token = m_token; }
    const std::string ts  = std::to_string(std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count());
    const std::string nc  = nonce();
    const std::string sig = md5_hex(std::string(kAppId) + ts + kVersion + kAppSec + nc + kAppId);
    const std::string url = std::string(kBase) + path + (query.empty() ? "" : "?" + query);
    auto http = method == "POST" ? Http::post(url) : Http::get(url);
    http.header("Xx-Device-Type", "web").header("Xx-Is-Cn", "1").header("Xx-Nonce", nc).header("Xx-Signature", sig).header("Xx-Timestamp", ts)
        .header("Xx-Version", kVersion).header("Content-Type", "application/json").header("XX-Token", token).header("XX-LANGUAGE", "US")
        .header("Origin", "https://cloud-universe.anycubic.com");
    if (method == "POST") http.set_post_body(body);
    unsigned status_code = 0;
    bool     ok          = false;
    http.timeout_max(20)
        .on_complete([&](std::string b, unsigned st) { out = std::move(b); status_code = st; ok = true; })
        .on_error([&](std::string b, std::string, unsigned st) { out = std::move(b); status_code = st; })
        .perform_sync();
    if (!ok) return "Não foi possível falar com a Anycubic Cloud. Verifique a internet e tente de novo.";
    if (status_code != 200) return "A Anycubic Cloud respondeu com erro (HTTP " + std::to_string(status_code) + ").";
    return {};
}

std::string AnycubicCloud::login_with_token(const std::string& token)
{
    if (token.size() < 16) return "Não foi possível ler a sessão da Anycubic.";
    { std::lock_guard<std::mutex> l(m_mutex); m_token = token; }
    std::string out;
    if (auto e = request("GET", "/user/profile/userInfo", "", "", out); !e.empty()) return e;
    json j = json::parse(out, nullptr, false);
    if (j.is_discarded() || !j.is_object()) return "Resposta inesperada da Anycubic Cloud (o serviço pode ter mudado).";
    if (!j.contains("data") || j["data"].is_null()) {
        std::lock_guard<std::mutex> l(m_mutex);
        m_token.clear();
        return "A Anycubic não aceitou a sessão. Entre de novo.";
    }
    {
        std::lock_guard<std::mutex> l(m_mutex);
        m_user = str_of(j["data"], "user_email");
        if (m_user.empty()) m_user = str_of(j["data"], "user_nickname");
        if (m_user.empty()) m_user = "conta Anycubic";
    }
    m_expired   = false;
    m_logged_in = true;
    session_store::save("anycubic", json{{"t", token}, {"u", user()}}.dump());
    start_poller();
    return refresh_devices();
}

std::string AnycubicCloud::restore()
{
    std::string plain;
    if (!session_store::load("anycubic", plain)) return "Sem sessão salva.";
    json j = json::parse(plain, nullptr, false);
    if (j.is_discarded() || !j.contains("t")) return "Sessão salva inválida.";
    { std::lock_guard<std::mutex> l(m_mutex); m_token = str_of(j, "t"); m_user = str_of(j, "u"); }
    m_expired   = false;
    m_logged_in = true;
    start_poller();
    return refresh_devices();
}

void AnycubicCloud::logout()
{
    m_logged_in = false;
    { std::lock_guard<std::mutex> l(m_mutex); m_token.clear(); m_user.clear(); m_devices.clear(); }
    session_store::remove("anycubic");
}

void AnycubicCloud::start_poller()
{
    if (m_poller.joinable()) return;
    m_stop   = false;
    m_poller = std::thread([this] {
        int waited = 0;
        while (!m_stop) {
            std::this_thread::sleep_for(std::chrono::seconds(1));
            if (++waited < 30) continue;
            waited = 0;
            if (m_logged_in && !m_expired) refresh_devices();
        }
    });
}

std::string AnycubicCloud::refresh_devices()
{
    if (!m_logged_in) return "Entre na conta Anycubic.";
    std::string out;
    if (auto e = request("GET", "/work/printer/printersStatus", "", "", out); !e.empty()) return e;
    json j = json::parse(out, nullptr, false);
    if (j.is_discarded() || !j.is_object()) return "Resposta inesperada da Anycubic Cloud (o serviço pode ter mudado).";
    if (!j.contains("data") || j["data"].is_null() || !j["data"].is_array()) {
        // A null data is how this API says "token no longer valid"
        m_expired = true;
        return "A sessão da Anycubic expirou. Entre de novo.";
    }
    std::vector<AnycubicDevice> list;
    for (const auto& p : j["data"]) {
        if (!p.is_object()) continue;
        AnycubicDevice d;
        d.id           = str_of(p, "id");
        d.key          = str_of(p, "key");
        d.name         = str_of(p, "name");
        d.model        = str_of(p, "model");
        d.machine_type = str_of(p, "machine_type");
        double n = 0;
        d.online = num_of(p, "device_status", n) && n == 1;   // 1 online, 2 offline
        d.busy   = num_of(p, "is_printing", n) && n == 2;     // 1 free, 2 busy
        // The running job, when the answer carries it (not documented: tried under the names the community uses)
        for (const char* k : {"project_id", "print_project_id"}) { d.project_id = str_of(p, k); if (!d.project_id.empty()) break; }
        if (d.project_id.empty() && p.contains("project") && p["project"].is_object()) d.project_id = str_of(p["project"], "id");
        if (p.contains("project") && p["project"].is_object()) {
            const auto& pr = p["project"];
            double v = 0;
            if (num_of(pr, "progress", v)) d.progress = (int) v;
            d.file = str_of(pr, "gcode_name");
            if (d.file.empty()) d.file = str_of(pr, "name");
        }
        if (p.contains("parameter") && p["parameter"].is_object()) {
            const auto& q = p["parameter"];
            double a = 0, b = 0, c = 0, e = 0;
            const bool t1 = num_of(q, "curr_nozzle_temp", a), t2 = num_of(q, "curr_hotbed_temp", b);
            num_of(q, "target_nozzle_temp", c); num_of(q, "target_hotbed_temp", e);
            if (t1 || t2) { d.has_temps = true; d.nozzle = a; d.bed = b; d.nozzle_target = c; d.bed_target = e; }
        }
        if (!d.id.empty()) list.push_back(std::move(d));
    }
    { std::lock_guard<std::mutex> l(m_mutex); m_devices = std::move(list); }
    m_expired = false;
    return {};
}

std::string AnycubicCloud::command(const std::string& printer_id, const std::string& project_id, const std::string& what)
{
    if (!m_logged_in) return "Entre na conta Anycubic.";
    int order = 0;
    if (what == "pause") order = 2;
    else if (what == "resume") order = 3;
    else if (what == "cancel") order = 4;
    else return "Comando desconhecido.";
    if (project_id.empty()) return "A Anycubic não informou qual impressão está em andamento; use o app da Anycubic para este comando.";
    long long pid = 0, jid = 0;
    try { pid = std::stoll(printer_id); jid = std::stoll(project_id); } catch (...) { return "Identificador de impressora inválido."; }
    json body = {{"order_id", order}, {"printer_id", pid}, {"project_id", jid}};
    std::string out;
    if (auto e = request("POST", "/work/operation/sendOrder", "", body.dump(), out); !e.empty()) return e;
    json j = json::parse(out, nullptr, false);
    if (j.is_discarded() || !j.is_object()) return "Resposta inesperada da Anycubic Cloud.";
    const int code = j.value("code", -1);
    if (code != 1 && code != 0 && code != 200) {
        const std::string msg = str_of(j, "msg");
        return msg.empty() ? "A Anycubic Cloud recusou o comando." : "A Anycubic Cloud recusou o comando: " + msg;
    }
    std::thread([this] { std::this_thread::sleep_for(std::chrono::seconds(3)); refresh_devices(); }).detach();
    return {};
}

} // namespace Slic3r
