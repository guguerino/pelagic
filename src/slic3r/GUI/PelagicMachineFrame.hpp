#ifndef __PELAGIC_MACHINE_FRAME_HPP__
#define __PELAGIC_MACHINE_FRAME_HPP__

// Pelagic: full control panel for Flashforge printers. It talks to FlashforgePrinterAgent directly, so every
// control the official plugin exposes is reachable (the stock Device tab only knows the Bambu-shaped subset).

#include <wx/frame.h>
#include "PelagicUi.hpp"
#include <wx/panel.h>
#include <wx/timer.h>
#include <memory>
#include <vector>

#include "slic3r/Utils/FlashforgePrinterAgent.hpp"

class wxButton;
class wxGauge;
class wxListCtrl;
class wxSimplebook;
class wxStaticText;
class wxTextCtrl;
class wxComboBox;
class wxPanel;
class wxScrolledWindow;

namespace Slic3r { namespace GUI {

namespace pelagic_ui { class Button; class Bar; class Pill; class Nav; }

// The control UI itself: embedded in the Device tab, or hosted by PelagicMachineFrame.
class PelagicMachineView : public wxPanel
{
public:
    explicit PelagicMachineView(wxWindow* parent);
    ~PelagicMachineView() override;
    void show_account_tab();
    void show_page(int index); // switch the side navigation (used by the UI tour)

private:

    std::shared_ptr<FlashforgePrinterAgent> agent() const;
    void                                    build_ui();
    wxPanel*                                build_overview_page(wxWindow* parent);
    wxPanel*                                build_temps_page(wxWindow* parent);
    wxPanel*                                build_motion_page(wxWindow* parent);
    wxPanel*                                build_material_page(wxWindow* parent);
    wxPanel*                                build_files_page(wxWindow* parent);

    void on_timer(wxTimerEvent&);
    void refresh_from(const FlashforgeStatus& s, bool connected);
    void refresh_slots(const FlashforgeStatus& s);
    void run(const wxString& what, std::function<int(FlashforgePrinterAgent&)> fn);
    void set_note(const wxString& text);
    void reload_files();
    void start_selected_file();
    void edit_slot(int slot_id, const wxString& material, const wxString& color);
    void edit_independent(const wxString& material, const wxString& color);

    wxTimer m_timer;
    class PelagicCameraPanel* m_camera{};
    wxSimplebook*       m_book{};
    pelagic_ui::Nav*    m_nav{};

    // header / status
    wxStaticText *m_title{}, *m_sub{}, *m_job{}, *m_times{}, *m_layers{}, *m_note{}, *m_extra{}, *m_percent{};
    pelagic_ui::Pill*   m_state{};
    pelagic_ui::Bar*    m_progress{};
    pelagic_ui::Button *m_pause{}, *m_resume{}, *m_cancel{};
    // overview temperature tiles
    wxStaticText *m_t_nozzle{}, *m_t_nozzle_s{}, *m_t_bed{}, *m_t_bed_s{}, *m_t_chamber{}, *m_t_chamber_s{};

    // temperatures
    wxStaticText *m_nozzle_now{}, *m_bed_now{}, *m_chamber_now{};
    pelagic_ui::Stepper *m_nozzle_set{}, *m_bed_set{}, *m_chamber_set{};
    // print adjust
    pelagic_ui::Stepper* m_z_off{};
    pelagic_ui::Slider *m_speed{}, *m_fan_cool{}, *m_fan_aux{}, *m_fan_chamber{};
    // accessories
    pelagic_ui::Toggle *m_light{}, *m_fan_int{}, *m_fan_ext{}, *m_fan_clear{};
    wxStaticText* m_ambient{};
    // motion
    double            m_step_mm{10};
    std::vector<wxWindow*> m_chamber_row;
    wxStaticText*     m_motion_banner{};
    wxWindow*         m_print_banner{};
    wxStaticText*     m_print_banner_text{};
    wxStaticText*     m_files_empty_text{};
    wxStaticText*     m_files_empty_title{};
    wxWindow*         m_files_refresh{};
    std::vector<wxWindow*> m_lock_ctrls; // locked while a print runs
    wxWindow*         m_files_empty{};
    wxWindow*         m_files_hdr{};
    bool              m_last_printing{false};
    void              sync_banner();
    pelagic_ui::Button* m_start_btn{};
    std::vector<pelagic_ui::Button*> m_step_chips, m_motion_btns;
    double            m_seen_nozzle_t{-999}, m_seen_bed_t{-999}, m_seen_chamber_t{-999};
    pelagic_ui::Stepper* m_extrude_len{};

    // material station
    wxPanel*      m_slots_panel{};
    wxStaticText* m_indep_label{};
    wxPanel*      m_indep_sw{};
    wxSizer*      m_chamber_tile{};
    wxWindow*     m_files_opts{};
    std::string   m_slots_signature;
    FlashforgeStatus m_last;

    // files
    wxListCtrl*                   m_files{};
    std::vector<FlashforgeFileInfo> m_file_infos;
    pelagic_ui::Toggle *m_opt_level{}, *m_opt_flow{}, *m_opt_first{}, *m_opt_timelapse{};

    bool m_updating_controls{false};
};

// Stand-alone window around the view (Help menu).
class PelagicMachineFrame : public wxFrame
{
public:
    // Opens the panel, or brings the existing one to the front.
    static void show_or_raise(wxWindow* parent, bool account_tab = false);
    static void tour_select(int page); // UI tour helper

private:
    explicit PelagicMachineFrame(wxWindow* parent);
    PelagicMachineView* m_view{};
};

}} // namespace Slic3r::GUI

#endif
