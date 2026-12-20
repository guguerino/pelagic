#ifndef __PELAGIC_DEVICE_HUB_HPP__
#define __PELAGIC_DEVICE_HUB_HPP__

// Pelagic: what the Device tab shows. Instead of opening on an empty, Bambu-shaped control interface:
//   * a printer preset of a brand Pelagic can drive natively (Flashforge) opens that brand's control view;
//   * otherwise "Select your machine": the brands, their account/connection state, and a way to add a printer;
//   * brands served by Orca's stock Device tab hand over to it.

#include <wx/panel.h>
#include "PelagicUi.hpp"
#include <wx/timer.h>
#include <string>
#include <vector>

class wxButton;
namespace Slic3r { namespace GUI { namespace pelagic_ui { class Button; } } }
class wxListBox;
class wxSimplebook;
class wxStaticText;

namespace Slic3r { namespace GUI {

class PelagicMachineView;

class PelagicDeviceHub : public wxPanel
{
public:
    enum class Page { List, Flashforge, Stock };

    PelagicDeviceHub(wxWindow* parent, wxWindow* monitor);

    // What the Device tab should show now.
    Page decide(bool has_selected_machine);
    void show_page(Page p);
    bool Show(bool show = true) override;

    // True when `agent id` of the edited printer preset is Flashforge.
    static bool current_is_flashforge();

private:
    wxPanel* build_list_page(wxWindow* parent);
    wxPanel* build_flashforge_page(wxWindow* parent);
    void     refresh();
    void     search();
    void     connect_selected();
    void     add_printer();
    wxWindow* card(wxWindow* parent, const wxString& title, const wxString& sub, wxStaticText** sub_out, pelagic_ui::Button** btn_out,
                   const wxString& button_label);

    wxWindow*     m_monitor{};
    wxTimer       m_timer;
    wxSimplebook* m_book{};
    // list page
    wxStaticText *m_ff_sub{}, *m_ff_hint{};
    pelagic_ui::Button *m_ff_open{}, *m_ff_login{};
    // flashforge page
    wxSimplebook* m_ff_book{};
    pelagic_ui::Nav* m_found{};
    wxStaticText *m_found_hint{}, *m_account_lbl{};
    pelagic_ui::Button *m_connect{}, *m_login2{};
    PelagicMachineView* m_view{};
    struct Entry
    {
        bool        cloud = false;
        std::string id, serial, topic, name;
        bool        operator==(const Entry& o) const { return cloud == o.cloud && id == o.id && name == o.name; }
    };
    std::vector<Entry> m_entries;

    bool        m_auto_tried{false};
    std::string m_last_brand;
    bool        m_forced_list{false};
    bool        m_stock{false};
};

}} // namespace Slic3r::GUI

#endif
