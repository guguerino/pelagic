#include "PelagicExplain.hpp"

#include "GUI_App.hpp"
#include "GUI.hpp"
#include "MainFrame.hpp"
#include "I18N.hpp"
#include "PelagicUi.hpp"
#include "slic3r/GUI/Widgets/WebView.hpp"
#include "libslic3r/Utils.hpp"

#include <boost/filesystem.hpp>
#include <boost/nowide/fstream.hpp>
#include <nlohmann/json.hpp>

#include <wx/dialog.h>
#include <wx/sizer.h>
#include <wx/webview.h>
#include <wx/weakref.h>
#include <wx/display.h>
#include <wx/popupwin.h>
#include <wx/stattext.h>
#include <wx/panel.h>
#include <wx/timer.h>
#include <cstdlib>

#include <map>
#include <mutex>

namespace Slic3r { namespace GUI {

namespace {

namespace ui = pelagic_ui;

std::mutex                        g_mutex;
bool                              g_loaded = false;
std::map<std::string, std::string> g_entries; // key -> entry as JSON text

boost::filesystem::path explain_dir() { return boost::filesystem::path(resources_dir()) / "pelagic" / "explain"; }

void load_locked()
{
    if (g_loaded) return;
    g_loaded = true;
    boost::nowide::ifstream f((explain_dir() / "settings_pt.json").string());
    if (!f) return;
    nlohmann::json j = nlohmann::json::parse(f, nullptr, false);
    if (j.is_discarded() || !j.is_object()) return;
    for (auto it = j.begin(); it != j.end(); ++it)
        if (it.value().is_object())
            g_entries[it.key()] = it.value().dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
}

std::string clean_key(std::string key)
{
    const size_t h = key.find('#'); // "line#1" style ids
    if (h != std::string::npos) key.erase(h);
    return key;
}

class ExplainDialog : public wxDialog
{
public:
    ExplainDialog(wxWindow* parent, const std::string& key, const wxString& label, const std::string& entry)
        : wxDialog(parent, wxID_ANY, _L("Entender esta opção"), wxDefaultPosition, wxSize(FromDIP(860), FromDIP(820)), wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER)
        , m_entry(entry)
        , m_key(key)
        , m_label(label)
    {
        SetBackgroundColour(ui::kAbyss);
        auto* v = new wxBoxSizer(wxVERTICAL);
        m_web = WebView::CreateWebView(this, wxString());
        if (m_web) {
            m_web->Bind(wxEVT_WEBVIEW_LOADED, [this](wxWebViewEvent&) { push(); });
            m_web->LoadURL(file_url_from_path(explain_dir() / "explain.html"));
            v->Add(m_web, 1, wxEXPAND);
        }
        auto* bar = new wxPanel(this);
        bar->SetBackgroundColour(ui::kCard);
        auto* bs = new wxBoxSizer(wxHORIZONTAL);
        bs->AddStretchSpacer();
        auto* close = new ui::Button(bar, _L("Fechar"), ui::Button::Primary);
        close->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { EndModal(wxID_OK); });
        bs->Add(close, 0, wxALL, 10);
        bar->SetSizer(bs);
        v->Add(bar, 0, wxEXPAND);
        SetSizer(v);
        SetEscapeId(wxID_CANCEL);
        CentreOnParent();
        if (const char* e = std::getenv("PELAGIC_EXPLAIN_AUTOCLOSE")) { // visual checks only
            Bind(wxEVT_TIMER, [this](wxTimerEvent&) { if (IsModal()) EndModal(wxID_OK); });
            m_close_timer.Start(std::atoi(e), wxTIMER_ONE_SHOT);
        }
    }

private:
    void push()
    {
        if (!m_web) return;
        const std::string js = "render(" + m_entry + "," + nlohmann::json(m_label.ToUTF8().data()).dump() + "," + nlohmann::json(m_key).dump() + ");";
        WebView::RunScript(m_web, wxString::FromUTF8(js));
    }
    wxTimer    m_close_timer{this};
    wxWebView* m_web{};
    std::string m_entry, m_key;
    wxString    m_label;
};


class HoverCard : public wxPopupWindow
{
public:
    explicit HoverCard(wxWindow* parent) : wxPopupWindow(parent, wxBORDER_NONE)
    {
        SetBackgroundColour(ui::kAbyss);
        m_card = ui::make_card(this);
        m_card->SetBackgroundColour(ui::kCard);
        auto* outer = new wxBoxSizer(wxVERTICAL);
        outer->Add(m_card, 1, wxEXPAND);
        SetSizer(outer);
        auto* v = new wxBoxSizer(wxVERTICAL);
        m_title = new wxStaticText(m_card, wxID_ANY, wxString());
        m_title->SetFont(ui::font_of(m_title, 1, true));
        m_title->SetForegroundColour(ui::kFoam);
        m_text = new wxStaticText(m_card, wxID_ANY, wxString());
        m_text->SetForegroundColour(ui::kMist);
        m_warn = new wxStaticText(m_card, wxID_ANY, wxString());
        m_warn->SetForegroundColour(ui::kWarn);
        m_btn = new ui::Button(m_card, wxString::FromUTF8("\xF0\x9F\x94\x8E  Ver explica\xC3\xA7\xC3\xA3o ilustrada"), ui::Button::Primary);
        m_btn->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) {
            const std::string key = m_key;
            const wxString    title = m_title->GetLabel();
            Hide();
            wxGetApp().CallAfter([key, title] { PelagicExplain::show(nullptr, key, title); });
        });
        v->Add(m_title, 0, wxLEFT | wxRIGHT | wxTOP, 14);
        v->Add(m_text, 0, wxLEFT | wxRIGHT | wxTOP, 14);
        v->Add(m_warn, 0, wxLEFT | wxRIGHT | wxTOP, 14);
        v->Add(m_btn, 0, wxALL, 14);
        m_card->SetSizer(v);
        m_poll.SetOwner(this);
        Bind(wxEVT_TIMER, &HoverCard::on_timer, this);
    }

    void present(const wxRect& label_rect, const wxString& title, const wxString& text, const wxString& warn, const std::string& key)
    {
        const bool same = key == m_key && title == m_last_title && text == m_last_text;
        m_label_rect = label_rect;
        m_idle = 0;
        if (same) {
            if (!IsShown() && !m_poll.IsRunning()) { m_delay = true; m_poll.Start(120); }
            return;
        }
        m_key = key;
        m_last_title = title;
        m_last_text  = text;
        m_title->SetLabel(title);
        const int wrap = FromDIP(380);
        m_text->SetLabel(text);
        m_text->Wrap(wrap);
        m_warn->SetLabel(warn);
        m_warn->Show(!warn.empty());
        if (!warn.empty()) m_warn->Wrap(wrap);
        m_btn->Show(!key.empty());
        m_card->Layout();
        m_card->GetSizer()->SetSizeHints(m_card);
        Layout();
        GetSizer()->SetSizeHints(this);
        Fit();
        wxPoint pos(label_rect.x + FromDIP(8), label_rect.GetBottom() + FromDIP(4));
        const wxRect area = wxDisplay(wxDisplay::GetFromPoint(label_rect.GetTopLeft()) == wxNOT_FOUND ? 0 : wxDisplay::GetFromPoint(label_rect.GetTopLeft())).GetClientArea();
        const wxSize sz = GetSize();
        if (pos.x + sz.x > area.GetRight()) pos.x = area.GetRight() - sz.x;
        if (pos.y + sz.y > area.GetBottom()) pos.y = label_rect.y - sz.y - FromDIP(4); // above when there is no room below
        if (pos.x < area.x) pos.x = area.x;
        SetPosition(pos);
        if (!IsShown()) {
            m_delay = true;
            m_idle  = 0;
        }
        if (!m_poll.IsRunning()) m_poll.Start(120);
    }

    void click_button() { wxCommandEvent e(wxEVT_BUTTON, m_btn->GetId()); e.SetEventObject(m_btn); m_btn->GetEventHandler()->ProcessEvent(e); }
    void dismiss() { m_poll.Stop(); m_delay = false; if (IsShown()) Hide(); }

private:
    void on_timer(wxTimerEvent&)
    {
        const wxPoint mouse = wxGetMousePosition();
        const bool on_label = m_label_rect.Contains(mouse) || std::getenv("PELAGIC_HOVER_FORCE");
        const bool on_card  = IsShown() && GetScreenRect().Contains(mouse);
        if (m_delay) {                       // appear only after the mouse rests on the name for a moment
            if (!on_label) { m_poll.Stop(); m_delay = false; return; }
            if ((m_idle += 120) >= 360) { m_delay = false; m_idle = 0; Show(); }
            return;
        }
        if (on_label || on_card) { m_idle = 0; return; }
        if ((m_idle += 120) >= 360) dismiss();
    }

    wxPanel*      m_card{};
    wxStaticText *m_title{}, *m_text{}, *m_warn{};
    ui::Button*   m_btn{};
    wxTimer       m_poll;
    wxRect        m_label_rect;
    std::string   m_key;
    wxString      m_last_title, m_last_text;
    int           m_idle{0};
    bool          m_delay{false};
};

wxWeakRef<HoverCard> g_card;

} // namespace

bool PelagicExplain::has(const std::string& key)
{
    std::lock_guard<std::mutex> l(g_mutex);
    load_locked();
    return g_entries.count(clean_key(key)) > 0;
}

size_t PelagicExplain::count()
{
    std::lock_guard<std::mutex> l(g_mutex);
    load_locked();
    return g_entries.size();
}

void PelagicExplain::show(wxWindow* parent, const std::string& key, const wxString& label)
{
    std::string entry;
    const std::string k = clean_key(key);
    {
        std::lock_guard<std::mutex> l(g_mutex);
        load_locked();
        auto it = g_entries.find(k);
        if (it == g_entries.end()) return;
        entry = it->second;
    }
    hide_hover();
    ExplainDialog dlg(parent ? parent : wxGetApp().mainframe ? static_cast<wxWindow*>(wxGetApp().mainframe) : nullptr, k, label, entry);
    dlg.ShowModal();
}

void PelagicExplain::show_hover(wxWindow* owner, const wxRect& label_rect, const wxString& title, const wxString& text, const wxString& warn, const std::string& key)
{
    if (!g_card) {
        wxWindow* top = owner ? wxGetTopLevelParent(owner) : static_cast<wxWindow*>(wxGetApp().mainframe);
        if (!top) return;
        g_card = new HoverCard(top);
    }
    g_card->present(label_rect, title, text, warn, has(key) ? clean_key(key) : std::string());
}

void PelagicExplain::test_click_hover()
{
    if (g_card) g_card->click_button();
}

void PelagicExplain::hide_hover()
{
    if (g_card) g_card->dismiss();
}

std::string PelagicExplain::link_for(const std::string& key) { return "pelagic-explain://" + clean_key(key); }

bool PelagicExplain::is_link(const std::string& url, std::string* key)
{
    static const std::string prefix = "pelagic-explain://";
    if (url.compare(0, prefix.size(), prefix) != 0) return false;
    if (key) {
        *key = url.substr(prefix.size());
        while (!key->empty() && key->back() == '/') key->pop_back();
    }
    return true;
}

}} // namespace Slic3r::GUI
