#include "SessionStore.hpp"

#include "libslic3r/Utils.hpp"

#include <boost/filesystem.hpp>
#include <openssl/evp.h>
#include <openssl/rand.h>
#include <openssl/sha.h>
#include <wx/utils.h>

#include <cstring>
#include <fstream>
#include <vector>

namespace Slic3r {
namespace {
std::string secret_path(const std::string& name) { return (boost::filesystem::path(Slic3r::data_dir()) / (name + ".session")).string(); }

std::vector<unsigned char> secret_key(const std::string& name)
{
    const std::string seed = "pelagic-" + name + ":" + wxGetUserId().ToStdString() + ":" + Slic3r::data_dir();
    std::vector<unsigned char> k(SHA256_DIGEST_LENGTH);
    SHA256(reinterpret_cast<const unsigned char*>(seed.data()), seed.size(), k.data());
    return k;
}

bool secret_save(const std::string& name, const std::string& plain)
{
    unsigned char iv[12];
    if (RAND_bytes(iv, sizeof(iv)) != 1) return false;
    const auto key = secret_key(name);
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
    const std::string path = secret_path(name);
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

bool secret_load(const std::string& name, std::string& plain_out)
{
    std::ifstream f(secret_path(name), std::ios::binary);
    if (!f) return false;
    std::string all((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    if (all.size() < 29) return false;
    unsigned char iv[12], tag[16];
    std::memcpy(iv, all.data(), 12);
    std::memcpy(tag, all.data() + 12, 16);
    const std::string ct = all.substr(28);
    const auto key = secret_key(name);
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

} // namespace

namespace session_store {
bool save(const std::string& name, const std::string& plain) { return secret_save(name, plain); }
bool load(const std::string& name, std::string& plain) { return secret_load(name, plain); }
void remove(const std::string& name)
{
    boost::system::error_code ec;
    boost::filesystem::remove(secret_path(name), ec);
}
} // namespace session_store
} // namespace Slic3r
