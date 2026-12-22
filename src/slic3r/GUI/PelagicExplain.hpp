#pragma once
// Pelagic: the "Entender esta opção" modal - an illustrated explanation for each setting of the interface.
// Content lives in resources/pelagic/explain/settings_pt.json (key = option key), drawn by explain.js.
#include <string>
#include <wx/string.h>
#include <wx/gdicmn.h>

class wxWindow;

namespace Slic3r { namespace GUI {

class PelagicExplain
{
public:
    // true when there is an explanation for this option key (e.g. "top_surface_line_width").
    static bool has(const std::string& key);
    // Opens the modal. `label` is the localized name shown as the title (may be empty).
    static void show(wxWindow* parent, const std::string& key, const wxString& label = wxString());
    // The markdown link that the hover summary uses to open the modal: pelagic-explain://<key>
    static std::string link_for(const std::string& key);
    static bool        is_link(const std::string& url, std::string* key = nullptr);
    // Hover card shown under a setting's name: title, the short description and a button "Ver explicação ilustrada".
    // `label_rect` is the setting name's rectangle in screen coordinates; the card stays while the mouse is on it or on the card.
    static void show_hover(wxWindow* owner, const wxRect& label_rect, const wxString& title, const wxString& text, const wxString& warn,
                           const std::string& key);
    static void hide_hover();
    static void test_click_hover(); // visual checks only
    // Number of options that have an explanation (for the settings page / diagnostics).
    static size_t count();
};

}} // namespace Slic3r::GUI
