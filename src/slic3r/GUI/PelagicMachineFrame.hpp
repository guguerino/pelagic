#ifndef __PELAGIC_MACHINE_FRAME_HPP__
#define __PELAGIC_MACHINE_FRAME_HPP__

// Pelagic: full control panel for Flashforge printers. It talks to FlashforgePrinterAgent directly, so every
// control the official plugin exposes is reachable (the stock Device tab only knows the Bambu-shaped subset).

#include <wx/frame.h>
#include <wx/panel.h>
#include <wx/timer.h>
#include <memory>
#include <vector>

#include "slic3r/Utils/FlashforgePrinterAgent.hpp"

class wxButton;
class wxCheckBox;
class wxGauge;
class wxListCtrl;
class wxNotebook;
class wxSlider;
class wxSpinCtrlDouble;
class wxStaticText;
class wxTextCtrl;
class wxComboBox;
class wxPanel;
class wxScrolledWindow;

namespace Slic3r { namespace GUI {

// The control UI itself: embedded in the Device tab, or hosted by PelagicMachineFrame.
class PelagicMachineView : public wxPanel
{
public:
    explicit PelagicMachineView(wxWindow* parent);
    ~PelagicMachineView() override;
    void show_account_tab();

private:

    std::shared_ptr<FlashforgePrinterAgent> agent() const;
    void                                    build_ui();
    wxPanel*                                build_status_page(wxWindow* parent);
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
    wxNotebook* m_nb{};

    // header / status
    wxStaticText *m_title{}, *m_sub{}, *m_state{}, *m_job{}, *m_times{}, *m_layers{}, *m_note{}, *m_extra{};
    wxGauge*      m_progress{};
    wxButton *m_pause{}, *m_resume{}, *m_cancel{};

    // temperatures
    wxStaticText *m_nozzle_now{}, *m_bed_now{}, *m_chamber_now{};
    wxSpinCtrlDouble *m_nozzle_set{}, *m_bed_set{}, *m_chamber_set{};
    // print adjust
    wxSpinCtrlDouble* m_z_off{};
    wxSlider *m_speed{}, *m_fan_cool{}, *m_fan_aux{}, *m_fan_chamber{};
    // accessories
    wxCheckBox *m_light{}, *m_fan_int{}, *m_fan_ext{}, *m_fan_clear{};
    wxStaticText* m_ambient{};
    // motion
    wxComboBox*       m_step{};
    wxSpinCtrlDouble* m_extrude_len{};

    // material station
    wxPanel*      m_slots_panel{};
    wxStaticText* m_indep_label{};
    std::string   m_slots_signature;
    FlashforgeStatus m_last;

    // files
    wxListCtrl*                   m_files{};
    std::vector<FlashforgeFileInfo> m_file_infos;
    wxCheckBox *m_opt_level{}, *m_opt_flow{}, *m_opt_first{}, *m_opt_timelapse{};

    bool m_updating_controls{false};
};

// Stand-alone window around the view (Help menu).
class PelagicMachineFrame : public wxFrame
{
public:
    // Opens the panel, or brings the existing one to the front.
    static void show_or_raise(wxWindow* parent, bool account_tab = false);

private:
    explicit PelagicMachineFrame(wxWindow* parent);
    PelagicMachineView* m_view{};
};

}} // namespace Slic3r::GUI

#endif
