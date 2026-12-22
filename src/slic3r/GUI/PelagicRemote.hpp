#ifndef __PELAGIC_REMOTE_HPP__
#define __PELAGIC_REMOTE_HPP__

// Pelagic: remote (cloud) view for printers that are reached through a brand account only.
// One generic window (status, progress, temperatures, pause/resume/cancel, light) fed by a brand provider.

#include <wx/frame.h>
#include <wx/timer.h>

#include <functional>
#include <string>

namespace Slic3r { namespace GUI {

struct RemoteInfo
{
    std::string brand, title, model, file;
    std::string web_url; // the brand's own cloud page, offered as a button
    bool        has_temps = true; // false when the brand's cloud does not tell
    bool        live = false; // updated by push (live channel) instead of polling
    bool        found = false, online = false, printing = false, paused = false, light = false, has_light = true;
    int         progress = 0, left_seconds = 0;
    double      nozzle = 0, nozzle_target = 0, bed = 0, bed_target = 0;
    std::string state_text;
};

// getter: fills RemoteInfo from the provider's cache. command: "pause" | "resume" | "cancel" | "light_on" | "light_off",
// returns "" on success or a message. refresh: asks the provider to re-read now (runs on a worker thread).
class PelagicRemoteView : public wxFrame
{
public:
    PelagicRemoteView(wxWindow* parent, const wxString& brand, std::function<RemoteInfo()> getter,
                      std::function<std::string(const std::string&)> command, std::function<void()> refresh);

private:
    void update();

    std::function<RemoteInfo()>                      m_get;
    std::function<std::string(const std::string&)>   m_cmd;
    std::function<void()>                            m_refresh;
    wxTimer                                          m_timer;
    wxWindow* m_idle_art{};
    wxStaticText *m_title{}, *m_sub{}, *m_banner{}, *m_file{}, *m_pct{}, *m_left{}, *m_temps{}, *m_note{}, *m_warn{};
    void         *m_pill{}, *m_bar{}, *m_pause{}, *m_resume{}, *m_cancel{}, *m_light{}, *m_web{};
    std::string   m_web_url;
    bool          m_busy{false};
};

}} // namespace Slic3r::GUI

#endif
