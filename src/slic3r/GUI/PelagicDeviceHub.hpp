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
class wxScrolledWindow;
class wxWrapSizer;
class wxSizer;

namespace Slic3r { namespace GUI {

namespace pelagic_ui { class Tile; class Flow; struct ModelInfo; }
class PelagicMachineView;

class PelagicDeviceHub : public wxPanel
{
public:
    void back_to_list() { m_forced_list = true; }
    enum class Page { List, Flashforge, Stock };
    // 0 list, 1 Flashforge control, 2 brand models

    PelagicDeviceHub(wxWindow* parent, wxWindow* monitor);

    // What the Device tab should show now.
    Page decide(bool has_selected_machine);
    void show_page(Page p);
    bool Show(bool show = true) override;

    // True when `agent id` of the edited printer preset is Flashforge.
    static bool current_is_flashforge();

    // Development aid for pelagic/scripts/ui-tour.sh: "brand:<vendor>" opens that brand's models,
    // "details:<vendor>:<model>" opens the model's detail dialog (it closes itself in tour mode).
    static void tour(const std::string& what);

private:
    wxPanel* build_list_page(wxWindow* parent);
    wxPanel* build_flashforge_page(wxWindow* parent);
    void     refresh();
    void     search();
    void     connect_selected();
    void     connect_entry(int i);
    wxPanel* build_brand_page(wxWindow* parent);
    void     open_brand(const std::string& vendor);
    void     rebuild_brands();
    void     rebuild_history();
    void     rebuild_machines();
    bool     use_model(const pelagic_ui::ModelInfo& m);
    void     show_model_details(const pelagic_ui::ModelInfo& m);
    void     show_entry_details(int i);
    void     show_brand_details(const std::string& vendor);
    void     add_printer();
    wxWindow* card(wxWindow* parent, const wxString& title, const wxString& sub, wxStaticText** sub_out, pelagic_ui::Button** btn_out,
                   const wxString& button_label);

    wxWindow*     m_monitor{};
    wxTimer       m_timer;
    wxSimplebook* m_book{};
    // list page
    wxStaticText *m_ff_sub{}, *m_ff_hint{};
    pelagic_ui::Button *m_ff_login{};
    wxStaticText      *m_acct_ff_lbl{}, *m_acct_bbl_lbl{}, *m_acct_cr_lbl{}, *m_acct_ac_lbl{};
    wxPanel*   m_hist_card{};
    wxBoxSizer* m_hist_rows{};
    unsigned   m_hist_ver{0};
    pelagic_ui::Button *m_acct_ff_btn{}, *m_acct_bbl_btn{}, *m_acct_cr_btn{}, *m_acct_ac_btn{};
    wxScrolledWindow* m_list_scroll{};
    pelagic_ui::Flow*      m_machine_grid{};
    pelagic_ui::Flow*      m_brand_grid{};
    pelagic_ui::Flow*      m_other_grid{};
    wxPanel*          m_machine_empty{};
    wxWindow*         m_machine_title{};
    pelagic_ui::Flow*      m_conn_grid{};
    wxPanel*          m_conn_panel{};
    // brand page
    wxScrolledWindow* m_brand_scroll{};
    pelagic_ui::Flow*      m_model_grid{};
    wxStaticText*     m_brand_title{};
    wxStaticText*     m_brand_sub{};
    wxTextCtrl*       m_model_search{};
    wxString          m_model_filter;
    std::string       m_brand_open;
    std::string       m_pending_connect_id;
    bool              m_pending_stock{false};
    bool              m_ff_account_known{false}, m_ff_account_in{false};
    // flashforge page
    wxSimplebook* m_ff_book{};
    wxStaticText *m_found_hint{}, *m_account_lbl{};
    pelagic_ui::Button *m_login2{};
    PelagicMachineView* m_view{};
    struct Entry
    {
        bool        cloud = false;
        std::string id, serial, topic, name, model, status, ip, brand; // brand: "" (Flashforge / LAN) or "Creality" (account)
        bool        operator==(const Entry& o) const
        {
            return cloud == o.cloud && brand == o.brand && id == o.id && name == o.name && model == o.model && status == o.status && ip == o.ip;
        }
    };
    std::vector<Entry> m_entries;

    bool        m_auto_tried{false};
    bool        m_cr_restored{false};
    std::string m_last_brand;
    bool        m_forced_list{false};
    bool        m_stock{false};
};

}} // namespace Slic3r::GUI

#endif
