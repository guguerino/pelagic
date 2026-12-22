#include "PelagicNotify.hpp"

#include "GUI_App.hpp"
#include "I18N.hpp"
#include "libslic3r/AppConfig.hpp"
#include "slic3r/Utils/AnycubicCloud.hpp"
#include "slic3r/Utils/CrealityCloud.hpp"
#include "slic3r/Utils/FlashforgeAccount.hpp"

#include <boost/algorithm/string/case_conv.hpp>
#include <boost/log/trivial.hpp>
#include <wx/event.h>
#include <wx/notifmsg.h>
#include <wx/timer.h>

#include <atomic>
#include <cstdlib>
#include <map>
#include <mutex>
#include <string>
#include <thread>

namespace Slic3r { namespace GUI {

namespace {
#define PT(s) wxString::FromUTF8(s)

enum class Kind { Unknown, Offline, Idle, Printing, Paused, Finished, Failed, Stopped };

struct Snap
{
    std::string brand, name, file;
    Kind        kind = Kind::Unknown;
};

Kind kind_of_text(const std::string& status)
{
    const std::string s = boost::to_lower_copy(status);
    if (s.find("print") != std::string::npos || s.find("busy") != std::string::npos) return Kind::Printing;
    if (s.find("pause") != std::string::npos) return Kind::Paused;
    if (s.find("offline") != std::string::npos || s == "off") return Kind::Offline;
    if (s.find("error") != std::string::npos || s.find("fault") != std::string::npos) return Kind::Failed;
    if (s.find("ready") != std::string::npos || s.find("idle") != std::string::npos || s.find("online") != std::string::npos || s.find("standby") != std::string::npos)
        return Kind::Idle;
    return Kind::Unknown;
}

std::map<std::string, Snap> collect()
{
    std::map<std::string, Snap> out;
    for (auto& d : FlashforgeAccount::get().devices()) {
        Snap s;
        s.brand = "Flashforge";
        s.name  = d.name.empty() ? d.model : d.name;
        s.kind  = kind_of_text(d.status);
        out["ff:" + d.id] = s;
    }
    for (auto& d : CrealityCloud::get().devices()) {
        Snap s;
        s.brand = "Creality";
        s.name  = d.alias.empty() ? d.name : d.alias;
        s.file  = d.file;
        if (!d.online) s.kind = Kind::Offline;
        else switch (d.state) {
            case 1: s.kind = Kind::Printing; break;
            case 5: s.kind = Kind::Paused; break;
            case 2: s.kind = Kind::Finished; break;
            case 3: s.kind = Kind::Failed; break;
            case 4: s.kind = Kind::Stopped; break;
            default: s.kind = Kind::Idle; break;
        }
        out["cr:" + d.name] = s;
    }
    for (auto& d : AnycubicCloud::get().devices()) {
        Snap s;
        s.brand = "Anycubic";
        s.name  = d.name.empty() ? d.model : d.name;
        s.file  = d.file;
        s.kind  = !d.online ? Kind::Offline : (d.busy ? Kind::Printing : Kind::Idle);
        out["ac:" + d.id] = s;
    }
    return out;
}

class Watcher : public wxEvtHandler
{
public:
    Watcher() : m_timer(this)
    {
        Bind(wxEVT_TIMER, [this](wxTimerEvent&) { tick(); });
        m_timer.Start(15000);
    }
    ~Watcher() override { m_timer.Stop(); }

private:
    static void show(const wxString& title, const wxString& text)
    {
        wxNotificationMessage n(title, text);
        n.Show(wxNotificationMessage::Timeout_Auto);
    }

    void tick()
    {
        // the Flashforge list is only re-read on events elsewhere: poll it here, once a minute, off the UI thread
        if (++m_ticks % 4 == 0 && FlashforgeAccount::get().logged_in() && !m_ff_busy.exchange(true))
            std::thread([this] { FlashforgeAccount::get().refresh_devices(); m_ff_busy = false; }).detach();
        const auto now = collect();
        const bool on  = PelagicNotify::enabled();
        for (const auto& [key, cur] : now) {
            auto it = m_last.find(key);
            if (it != m_last.end() && on) {
                const Snap& old = it->second;
                const wxString who = wxString::FromUTF8(cur.name) + PT("  ·  ") + wxString::FromUTF8(cur.brand);
                const wxString file = cur.file.empty() ? wxString() : PT("\n") + wxString::FromUTF8(cur.file);
                const bool was_printing = old.kind == Kind::Printing || old.kind == Kind::Paused;
                if (was_printing && cur.kind == Kind::Finished)
                    show(PT("Impressão concluída"), who + file);
                else if (was_printing && cur.kind == Kind::Failed)
                    show(PT("A impressão falhou"), who + file);
                else if (was_printing && cur.kind == Kind::Stopped)
                    show(PT("Impressão interrompida"), who + file);
                else if (old.kind == Kind::Printing && cur.kind == Kind::Idle)
                    show(PT("Impressora livre"), who + PT("\nA impressão terminou (ou foi parada na impressora)."));
                else if (was_printing && cur.kind == Kind::Offline) {
                    // a printer that drops off the cloud for one poll is common; warn only if it stays away
                    if (++m_offline[key] == 2)
                        show(PT("Impressora offline"), who + PT("\nPerdeu a conexão durante a impressão."));
                } else if (cur.kind != Kind::Offline)
                    m_offline[key] = 0;
            }
            // remember the last state that matters; a short gap (Unknown) must not erase "was printing"
            if (cur.kind != Kind::Unknown && !(cur.kind == Kind::Offline && it != m_last.end() &&
                                               (it->second.kind == Kind::Printing || it->second.kind == Kind::Paused) && m_offline[key] < 2))
                m_last[key] = cur;
        }
    }

    wxTimer                  m_timer;
    int                      m_ticks{0};
    std::atomic<bool>        m_ff_busy{false};
    std::map<std::string, Snap> m_last;
    std::map<std::string, int>  m_offline;
};
} // namespace

void PelagicNotify::restore_sessions_once()
{
    static std::once_flag once;
    std::call_once(once, [] {
        if (CrealityCloud::get().has_saved_session())
            std::thread([] { CrealityCloud::get().restore(); }).detach();
        if (AnycubicCloud::get().has_saved_session())
            std::thread([] { AnycubicCloud::get().restore(); }).detach();
    });
}

void PelagicNotify::start()
{
    static Watcher* w = nullptr;
    if (w || std::getenv("PELAGIC_DEMO")) return;
    restore_sessions_once();
    w = new Watcher(); // lives as long as the app
    if (std::getenv("PELAGIC_NOTIFY_TEST")) { // checks that the system really shows a notice; the result goes to the log
        auto* t = new wxTimer();
        t->Bind(wxEVT_TIMER, [t](wxTimerEvent&) {
            wxNotificationMessage n(PT("Impressão concluída"), PT("Teste do Pelagic  ·  nada foi impresso"));
            const bool ok = n.Show(wxNotificationMessage::Timeout_Auto);
            BOOST_LOG_TRIVIAL(info) << "PelagicNotify test notice shown: " << ok;
            wxTheApp->CallAfter([t] { delete t; });
        });
        t->StartOnce(8000);
    }
}

bool PelagicNotify::enabled()
{
    auto* cfg = wxGetApp().app_config;
    return !cfg || cfg->get("pelagic_notify") != "0";
}

void PelagicNotify::set_enabled(bool on)
{
    if (auto* cfg = wxGetApp().app_config) cfg->set("pelagic_notify", on ? "1" : "0");
}

}} // namespace Slic3r::GUI
