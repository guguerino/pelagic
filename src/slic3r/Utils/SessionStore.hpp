#ifndef __SESSION_STORE_HPP__
#define __SESSION_STORE_HPP__

// Pelagic: small encrypted file store for cloud session tokens (AES-256-GCM, key derived from the OS user and the data
// folder, file mode 0600) in "<data dir>/<name>.session". Never holds passwords.

#include <string>

namespace Slic3r { namespace session_store {

bool save(const std::string& name, const std::string& plain);
bool load(const std::string& name, std::string& plain);
void remove(const std::string& name);

}} // namespace Slic3r::session_store

#endif
