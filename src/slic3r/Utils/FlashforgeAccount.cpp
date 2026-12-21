#include "FlashforgeAccount.hpp"
#include "FlashforgePrinterAgent.hpp"
#include "flashforge/FreeInDestructor.h"

#include <boost/log/trivial.hpp>
#include <boost/uuid/uuid.hpp>
#include <boost/uuid/uuid_generators.hpp>
#include <boost/uuid/uuid_io.hpp>

#include <wx/secretstore.h>
#include <wx/utils.h>
#include <openssl/evp.h>
#include <openssl/rand.h>
#include <openssl/sha.h>
#include <boost/filesystem.hpp>
#include <fstream>
#include "libslic3r/Utils.hpp"
#include <wx/string.h>

#include <algorithm>
#include <chrono>
#include <cstring>

namespace Slic3r {

namespace {
constexpr const char* kSecretService = "Pelagic/Flashforge";
constexpr const char* kLanguage      = "en"; // the plugin supports en/zh/de/fr/es/ja/ko; messages come back in this language
constexpr int         kTimeout       = 15000;
#ifdef _WIN32
constexpr long long kAppId = 31, kPlatId = 14;
#else
constexpr long long kAppId = 31, kPlatId = 15; // the ids Flash Studio sends for its macOS build
#endif

std::string S(const char* s) { return s ? std::string(s) : std::string(); }

// Session storage: an AES-256-GCM file in the app data dir (mode 0600). The macOS Keychain is not used, because
// its per-binary access prompt reappears after every rebuild of an app signed with a local certificate.
std::string secret_path() { return (boost::filesystem::path(Slic3r::data_dir()) / "flashforge.session").string(); }

std::vector<unsigned char> secret_key()
{
    const std::string seed = "pelagic-flashforge:" + wxGetUserId().ToStdString() + ":" + Slic3r::data_dir();
    std::vector<unsigned char> k(SHA256_DIGEST_LENGTH);
    SHA256(reinterpret_cast<const unsigned char*>(seed.data()), seed.size(), k.data());
    return k;
}

bool secret_save(const std::string& user, const std::string& refresh)
{
    const std::string plain = user + "\n" + refresh;
    unsigned char iv[12];
    if (RAND_bytes(iv, sizeof(iv)) != 1)
        return false;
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
    if (c)
        EVP_CIPHER_CTX_free(c);
    if (!ok)
        return false;
    const std::string path = secret_path();
    {
        std::ofstream f(path, std::ios::binary | std::ios::trunc);
        if (!f)
            return false;
        f.write(reinterpret_cast<const char*>(iv), 12);
        f.write(reinterpret_cast<const char*>(tag), 16);
        f.write(ct.data(), (std::streamsize) ct.size());
    }
    boost::filesystem::permissions(path, boost::filesystem::owner_read | boost::filesystem::owner_write);
    return true;
}

bool secret_load(std::string& user, std::string& refresh)
{
    std::ifstream f(secret_path(), std::ios::binary);
    if (!f)
        return false;
    std::string all((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    if (all.size() < 29)
        return false;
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
    if (c)
        EVP_CIPHER_CTX_free(c);
    if (!ok)
        return false;
    const size_t nl = plain.find('\n');
    if (nl == std::string::npos)
        return false;
    user    = plain.substr(0, nl);
    refresh = plain.substr(nl + 1);
    return !refresh.empty();
}

void client_forget();
void secret_delete()
{
    boost::system::error_code ec;
    boost::filesystem::remove(secret_path(), ec);
    client_forget();
}


long long now_s() { return std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch()).count(); }

// One stable id per installation (not per launch): the Flashforge account keeps a list of bound clients, and a new random
// id on every start both fills that list and can push other apps (Flash Studio) out of the account.
std::string client_path() { return (boost::filesystem::path(Slic3r::data_dir()) / "flashforge.client").string(); }

std::string make_client_id(bool& fresh)
{
    fresh = false;
    {
        std::ifstream f(client_path());
        std::string   id;
        if (f && std::getline(f, id) && id.rfind("pc_", 0) == 0 && id.size() > 10)
            return id;
    }
    std::string u = boost::uuids::to_string(boost::uuids::random_generator()());
    u.erase(std::remove(u.begin(), u.end(), '-'), u.end());
    const std::string id = "pc_" + u;
    std::ofstream(client_path(), std::ios::trunc) << id << "\n";
    fresh = true;
    return id;
}

void client_forget()
{
    boost::system::error_code ec;
    boost::filesystem::remove(client_path(), ec);
}

std::string plugin_missing() { return "Plugin oficial da Flashforge indisponível: " + FlashforgePrinterAgent::plugin_error(); }

std::string describe(int rc, char* message, fnet::FlashNetworkIntfc* api)
{
    std::string m = S(message);
    if (message && api)
        api->freeString(message);
    if (!m.empty())
        return m;
    return "Falha na comunicação com a Flashforge (código " + std::to_string(rc) + "). Verifique a internet e tente de novo.";
}
} // namespace

FlashforgeAccount& FlashforgeAccount::get()
{
    static FlashforgeAccount a;
    return a;
}

FlashforgeAccount::~FlashforgeAccount()
{
    m_stop = true;
    if (m_keeper.joinable())
        m_keeper.detach(); // process exit; the thread only sleeps and checks m_stop
}

void FlashforgeAccount::set_on_change(std::function<void()> fn)
{
    std::lock_guard<std::mutex> l(m_mutex);
    m_on_change = std::move(fn);
}

void FlashforgeAccount::notify()
{
    std::function<void()> fn;
    {
        std::lock_guard<std::mutex> l(m_mutex);
        fn = m_on_change;
    }
    if (fn)
        fn();
}

bool FlashforgeAccount::logged_in() const { return m_logged_in; }

FlashforgeProfile FlashforgeAccount::profile() const
{
    std::lock_guard<std::mutex> l(m_mutex);
    return m_profile;
}

std::string FlashforgeAccount::last_user() const
{
    std::lock_guard<std::mutex> l(m_mutex);
    if (!m_user.empty())
        return m_user;
    std::string u, r;
    if (secret_load(u, r))
        return u;
    return {};
}

bool FlashforgeAccount::has_saved_session() const
{
    std::string u, r;
    return secret_load(u, r);
}

std::string FlashforgeAccount::login_password(const std::string& user, const std::string& password)
{
    auto* api = FlashforgePrinterAgent::plugin_api();
    if (!api)
        return plugin_missing();
    if (user.empty() || password.empty())
        return "Informe a conta e a senha.";
    fnet_token_data_t* tok = nullptr;
    char*              msg = nullptr;
    int                rc  = api->getTokenByPassword(user.c_str(), password.c_str(), kLanguage, &tok, &msg, kTimeout);
    if (rc != FNET_OK || !tok) {
        return describe(rc, msg, api);
    }
    if (msg)
        api->freeString(msg);
    fnet::FreeInDestructor freeTok(tok, api->freeToken);
    return open_session(S(tok->accessToken), S(tok->refreshToken), tok->expiresIn, user);
}

std::string FlashforgeAccount::send_sms_code(const std::string& phone)
{
    auto* api = FlashforgePrinterAgent::plugin_api();
    if (!api)
        return plugin_missing();
    if (phone.empty())
        return "Informe o número de telefone.";
    char* msg = nullptr;
    int   rc  = api->sendSMSCode(phone.c_str(), kLanguage, &msg, kTimeout);
    if (rc != FNET_OK)
        return describe(rc, msg, api);
    if (msg)
        api->freeString(msg);
    return {};
}

std::string FlashforgeAccount::login_sms(const std::string& user, const std::string& code)
{
    auto* api = FlashforgePrinterAgent::plugin_api();
    if (!api)
        return plugin_missing();
    if (user.empty() || code.empty())
        return "Informe o telefone e o código recebido.";
    fnet_token_data_t* tok = nullptr;
    char*              msg = nullptr;
    int                rc  = api->getTokenBySMSCode(user.c_str(), code.c_str(), kLanguage, &tok, &msg, kTimeout);
    if (rc != FNET_OK || !tok)
        return describe(rc, msg, api);
    if (msg)
        api->freeString(msg);
    fnet::FreeInDestructor freeTok(tok, api->freeToken);
    return open_session(S(tok->accessToken), S(tok->refreshToken), tok->expiresIn, user);
}

std::string FlashforgeAccount::login_with_token(const std::string& access, const std::string& refresh, int expires_in)
{
    return open_session(access, refresh, expires_in, std::string());
}

std::string FlashforgeAccount::restore()
{
    auto* api = FlashforgePrinterAgent::plugin_api();
    if (!api)
        return plugin_missing();
    std::string saved_user, refresh;
    if (!secret_load(saved_user, refresh))
        return "Sem sessão salva.";
    fnet_token_data_t* tok = nullptr;
    char*              msg = nullptr;
    int                rc  = api->refreshToken(refresh.c_str(), kLanguage, &tok, &msg, kTimeout);
    if (rc != FNET_OK || !tok)
        return describe(rc, msg, api);
    if (msg)
        api->freeString(msg);
    fnet::FreeInDestructor freeTok(tok, api->freeToken);
    return open_session(S(tok->accessToken), S(tok->refreshToken), tok->expiresIn, saved_user);
}

std::string FlashforgeAccount::open_session(const std::string& access, const std::string& refresh, int expires_in, const std::string& user)
{
    auto* api = FlashforgePrinterAgent::plugin_api();
    if (!api)
        return plugin_missing();
    if (access.empty())
        return "A Flashforge não devolveu um token de acesso.";

    // Same sequence Flash Studio runs after a login: profile, account relation, then the device list.
    fnet_user_profile_t* prof = nullptr;
    int                  rc   = api->getUserProfile(access.c_str(), &prof, kTimeout);
    if (rc != FNET_OK || !prof)
        return "Não foi possível ler o perfil da conta (código " + std::to_string(rc) + ").";
    FlashforgeProfile p;
    p.uid      = S(prof->uid);
    p.nickname = S(prof->nickname);
    p.email    = S(prof->email);
    api->freeUserProfile(prof);

    bool              fresh_client = false;
    const std::string cid          = make_client_id(fresh_client);
    if (fresh_client) { // bind this installation to the account once, not at every start
        fnet_bind_account_relp_result_t* br = nullptr;
        rc = api->bindAccountRelp(cid.c_str(), access.c_str(), p.email.c_str(), &br, kTimeout);
        if (br)
            api->freeBindAccountRelpResult(br);
        if (rc != FNET_OK)
            BOOST_LOG_TRIVIAL(warning) << "FlashforgeAccount: bindAccountRelp rc=" << rc;
    }

    const std::string who = user.empty() ? (p.email.empty() ? p.nickname : p.email) : user;
    {
        std::lock_guard<std::mutex> l(m_mutex);
        m_access     = access;
        m_refresh    = refresh;
        m_user       = who;
        m_client_id  = cid;
        m_profile    = p;
        m_expires_at = now_s() + (expires_in > 0 ? expires_in : 3600);
    }

    // Keep only the refresh token, never the password.
    if (!refresh.empty()) {
        secret_save(who, refresh);
    }

    m_logged_in = true;
    if (!m_keeper.joinable()) {
        m_stop   = false;
        m_keeper = std::thread([this] { keeper_loop(); });
    }
    refresh_devices();
    notify();
    BOOST_LOG_TRIVIAL(info) << "FlashforgeAccount: session open";
    return {};
}

std::string FlashforgeAccount::ensure_token(std::string& access_out)
{
    std::string refresh, user;
    {
        std::lock_guard<std::mutex> l(m_mutex);
        if (!m_logged_in)
            return "Faça login na conta Flashforge.";
        if (m_expires_at - now_s() > 120) {
            access_out = m_access;
            return {};
        }
        refresh = m_refresh;
        user    = m_user;
    }
    auto* api = FlashforgePrinterAgent::plugin_api();
    if (!api)
        return plugin_missing();
    fnet_token_data_t* tok = nullptr;
    char*              msg = nullptr;
    int                rc  = api->refreshToken(refresh.c_str(), kLanguage, &tok, &msg, kTimeout);
    if (rc != FNET_OK || !tok) {
        std::string m = describe(rc, msg, api);
        // 401-like answers mean the session is over; other errors (offline) keep it for the next try.
        return m;
    }
    if (msg)
        api->freeString(msg);
    fnet::FreeInDestructor freeTok(tok, api->freeToken);
    {
        std::lock_guard<std::mutex> l(m_mutex);
        m_access     = S(tok->accessToken);
        if (tok->refreshToken && *tok->refreshToken)
            m_refresh = S(tok->refreshToken);
        m_expires_at = now_s() + (tok->expiresIn > 0 ? tok->expiresIn : 3600);
        access_out   = m_access;
        refresh      = m_refresh;
    }
    if (!refresh.empty())
        secret_save(user, refresh);
    return {};
}

void FlashforgeAccount::keeper_loop()
{
    int tick = 0;
    while (!m_stop) {
        for (int i = 0; i < 10 && !m_stop; ++i)
            std::this_thread::sleep_for(std::chrono::seconds(1));
        if (m_stop || !m_logged_in)
            continue;
        std::string tok;
        ensure_token(tok); // refreshes when close to expiry
        if (++tick % 3 == 0)
            refresh_devices();
    }
}

std::string FlashforgeAccount::access_token(std::string& access, std::string& client_id)
{
    std::string err = ensure_token(access);
    if (!err.empty())
        return err;
    std::lock_guard<std::mutex> l(m_mutex);
    client_id = m_client_id;
    return {};
}

std::string FlashforgeAccount::refresh_devices()
{
    auto* api = FlashforgePrinterAgent::plugin_api();
    if (!api)
        return plugin_missing();
    std::string access, cid;
    std::string err = ensure_token(access);
    if (!err.empty())
        return err;
    {
        std::lock_guard<std::mutex> l(m_mutex);
        cid = m_client_id;
    }
    fnet_wan_dev_info_t* infos = nullptr;
    int                  cnt   = 0;
    int                  rc    = api->getWanDevList(cid.c_str(), access.c_str(), kAppId, kPlatId, &infos, &cnt, kTimeout);
    if (rc != FNET_OK)
        return "Não foi possível listar as impressoras da conta (código " + std::to_string(rc) + ").";
    std::vector<FlashforgeCloudDevice> out;
    for (int i = 0; infos && i < cnt; ++i) {
        FlashforgeCloudDevice d;
        d.id       = S(infos[i].devId);
        d.name     = S(infos[i].name);
        d.model    = S(infos[i].model);
        d.status   = S(infos[i].status);
        d.serial   = S(infos[i].serialNumber);
        d.topic    = S(infos[i].devTopic);
        d.location = S(infos[i].location);
        out.push_back(std::move(d));
    }
    if (infos)
        api->freeWanDevList(infos, cnt);
    {
        std::lock_guard<std::mutex> l(m_mutex);
        m_devices = std::move(out);
    }
    notify();
    return {};
}

std::vector<FlashforgeCloudDevice> FlashforgeAccount::devices() const
{
    std::lock_guard<std::mutex> l(m_mutex);
    return m_devices;
}

std::string FlashforgeAccount::bind_lan_device(const std::string& ip, unsigned short port, const std::string& serial, unsigned short pid,
                                               const std::string& name)
{
    auto* api = FlashforgePrinterAgent::plugin_api();
    if (!api)
        return plugin_missing();
    std::string access, cid;
    std::string err = ensure_token(access);
    if (!err.empty())
        return err;
    {
        std::lock_guard<std::mutex> l(m_mutex);
        cid = m_client_id;
    }
    fnet_wan_dev_bind_data_t* bd = nullptr;
    int rc = api->bindWanDev(cid.c_str(), access.c_str(), serial.c_str(), pid, name.c_str(), 0, &bd, kTimeout);
    if (bd)
        api->freeBindData(bd);
    if (rc != FNET_OK)
        return "A Flashforge recusou vincular a impressora (código " + std::to_string(rc) + ").";
    // Same as Flash Studio: tell the printer on the LAN that it now belongs to the account (retry a few times).
    for (int i = 0; i < 3; ++i) {
        if (api->notifyLanDevWanBind(ip.c_str(), port, serial.c_str(), 5000) == FNET_OK)
            break;
        std::this_thread::sleep_for(std::chrono::seconds(2));
    }
    refresh_devices();
    return {};
}

std::string FlashforgeAccount::unbind_device(const std::string& dev_id)
{
    auto* api = FlashforgePrinterAgent::plugin_api();
    if (!api)
        return plugin_missing();
    std::string access, cid;
    std::string err = ensure_token(access);
    if (!err.empty())
        return err;
    {
        std::lock_guard<std::mutex> l(m_mutex);
        cid = m_client_id;
    }
    int rc = api->unbindWanDev(cid.c_str(), access.c_str(), dev_id.c_str(), kTimeout);
    if (rc != FNET_OK)
        return "A Flashforge recusou desvincular a impressora (código " + std::to_string(rc) + ").";
    refresh_devices();
    return {};
}

void FlashforgeAccount::logout()
{
    auto*       api = FlashforgePrinterAgent::plugin_api();
    std::string access;
    {
        std::lock_guard<std::mutex> l(m_mutex);
        access = m_access;
    }
    if (api && !access.empty())
        api->signOut(access.c_str(), 5000);
    {
        std::lock_guard<std::mutex> l(m_mutex);
        m_access.clear();
        m_refresh.clear();
        m_profile = {};
        m_devices.clear();
        m_expires_at = 0;
    }
    m_logged_in = false;
    secret_delete();
    notify();
}

} // namespace Slic3r
