#include "PelagicMachineFrame.hpp"
#include <wx/toplevel.h>
#include "PelagicCamera.hpp"
#include "PelagicUi.hpp"

#include "GUI_App.hpp"
#include "MainFrame.hpp"
#include "PelagicAccount.hpp"
#include "slic3r/Utils/FlashforgeAccount.hpp"
#include "slic3r/Utils/NetworkAgent.hpp"

#include <wx/app.h>
#include <wx/button.h>
#include <wx/checkbox.h>
#include <wx/colordlg.h>
#include <wx/combobox.h>
#include <wx/dialog.h>
#include <wx/gauge.h>
#include <wx/image.h>
#include <wx/listctrl.h>
#include <wx/msgdlg.h>
#include <wx/simplebook.h>
#include <wx/panel.h>
#include <wx/scrolwin.h>
#include <wx/sizer.h>
#include <wx/slider.h>
#include <wx/spinctrl.h>
#include <wx/statbmp.h>
#include <wx/stattext.h>
#include <wx/statline.h>
#include <wx/sstream.h>
#include <wx/weakref.h>
#include <wx/wfstream.h>
#include <wx/mstream.h>

#include <algorithm>
#include <cmath>
#include <set>

namespace Slic3r { namespace GUI {

namespace ui = pelagic_ui;

namespace {

// Pelagic palette (pelagic/branding/BRAND.md)
const wxColour kAbyss(0x04, 0x14, 0x1D), kDeep(0x0B, 0x3B, 0x4D), kCyan(0x5B, 0xE6, 0xD6), kOcean(0x0F, 0x9B, 0xB0),
    kFoam(0xF2, 0xFF, 0xFD), kMist(0x9F, 0xD9, 0xD3), kTide(0x84, 0xB4, 0xBA);

wxString PT(const char* utf8) { return wxString::FromUTF8(utf8); }

wxString state_text(const std::string& s)
{
    if (s == "ready") return PT("Pronta");
    if (s == "busy") return PT("Ocupada");
    if (s == "calibrate_doing") return PT("Calibrando");
    if (s == "error") return PT("Erro");
    if (s == "heating") return PT("Aquecendo");
    if (s == "printing") return PT("Imprimindo");
    if (s == "pausing") return PT("Pausando");
    if (s == "pause") return PT("Pausada");
    if (s == "canceling") return PT("Cancelando");
    if (s == "cancel") return PT("Cancelada");
    if (s == "completed") return PT("Concluída");
    return s.empty() ? PT("—") : wxString::FromUTF8(s);
}

wxString hms(double seconds)
{
    const long t = std::lround(std::max(0.0, seconds));
    return wxString::Format("%ld:%02ld:%02ld", t / 3600, (t / 60) % 60, t % 60);
}

wxColour state_colour(const std::string& s)
{
    if (s == "printing") return ui::kCyan;
    if (s == "ready" || s == "completed") return ui::kOk;
    if (s == "heating" || s == "pause" || s == "pausing" || s == "busy" || s == "calibrate_doing") return ui::kWarn;
    if (s == "error") return ui::kDanger;
    return ui::kMist;
}

// Sensors that are absent report absurd values (e.g. -75 C on a printer without chamber sensor).
bool temp_ok(double v) { return v > -20.0 && v < 500.0; }

wxColour parse_color(const std::string& c)
{
    wxColour col;
    if (!c.empty() && col.Set(wxString::FromUTF8(c)))
        return col;
    return wxColour(90, 100, 105);
}

std::string to_hex(const wxColour& c) { return std::string(c.GetAsString(wxC2S_HTML_SYNTAX).ToUTF8().data()); }

const char* const kMaterials[] = {"PLA", "PLA-CF", "PLA Silk", "PETG", "PETG-CF", "ABS", "ASA", "TPU", "PA", "PA-CF", "PC", "PVA", "HIPS", "PET-CF"};

// Material + colour editor used by the station slots and the independent spool.
bool edit_material_dialog(wxWindow* parent, const wxString& title, wxString& material, wxString& color_hex)
{
    wxDialog dlg(parent, wxID_ANY, title);
    auto*    v   = new wxBoxSizer(wxVERTICAL);
    auto*    row = new wxBoxSizer(wxHORIZONTAL);
    auto*    mat = new wxComboBox(&dlg, wxID_ANY, material, wxDefaultPosition, wxSize(160, -1));
    for (auto* m : kMaterials)
        mat->Append(m);
    wxColour col = parse_color(std::string(color_hex.ToUTF8().data()));
    auto*    sw  = new wxButton(&dlg, wxID_ANY, PT("Cor…"));
    sw->SetBackgroundColour(col);
    sw->Bind(wxEVT_BUTTON, [&](wxCommandEvent&) {
        wxColourData cd;
        cd.SetColour(col);
        wxColourDialog cdlg(&dlg, &cd);
        if (cdlg.ShowModal() == wxID_OK) {
            col = cdlg.GetColourData().GetColour();
            sw->SetBackgroundColour(col);
            sw->Refresh();
        }
    });
    row->Add(new wxStaticText(&dlg, wxID_ANY, PT("Material")), 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 8);
    row->Add(mat, 1, wxRIGHT, 12);
    row->Add(sw, 0);
    v->Add(row, 0, wxALL | wxEXPAND, 14);
    v->Add(dlg.CreateStdDialogButtonSizer(wxOK | wxCANCEL), 0, wxALL | wxALIGN_RIGHT, 10);
    dlg.SetSizerAndFit(v);
    if (dlg.ShowModal() != wxID_OK)
        return false;
    material  = mat->GetValue();
    color_hex = wxString::FromUTF8(to_hex(col));
    return true;
}

wxStaticText* heading(wxWindow* p, const wxString& text)
{
    auto* t = new wxStaticText(p, wxID_ANY, text);
    auto  f = t->GetFont();
    f.SetWeight(wxFONTWEIGHT_BOLD);
    f.SetPointSize(f.GetPointSize() + 3);
    t->SetFont(f);
    t->SetForegroundColour(kFoam);
    return t;
}

ui::Stepper* spin(wxWindow* p, double lo, double hi, double val, double inc, int digits = 0, const wxString& unit = wxEmptyString)
{
    return new ui::Stepper(p, lo, hi, val, inc, digits, unit);
}

// Demonstration data (PELAGIC_DEMO=1): lets the panel be shown and reviewed without a printer or an account.
bool demo_mode() { static const bool d = std::getenv("PELAGIC_DEMO") != nullptr; return d; }

FlashforgeStatus demo_status()
{
    FlashforgeStatus s;
    s.valid = true; s.name = "Creator 5"; s.model_pid_hex = "0x0028"; s.firmware = "2.0.0-1.3.1"; s.ip = "192.168.15.35";
    s.status = "printing"; s.file_name = "Chaveiro Pelagic 5cm - 24 un.3mf"; s.progress = 0.55; s.print_seconds = 3464; s.estimated_seconds = 6288;
    s.layer = 135; s.target_layer = 246; s.fill_percent = 15; s.speed_now = 120; s.speed_percent = 100;
    s.nozzle = 209; s.nozzle_target = 210; s.bed = 60; s.bed_target = 60; s.chamber = -75; s.chamber_target = 0;
    s.light_on = true; s.disk_free_gb = 9.8; s.total_print_minutes = 12480; s.tvoc = 0.02;
    s.has_station = true; s.station_slots = 4; s.station_current = 1;
    const char* mats[4] = {"PLA", "PLA Silk", "PETG", "TPU"};
    const char* cols[4] = {"#F2FFFD", "#5BE6D6", "#FF9F5A", "#8A63D2"};
    for (int i = 0; i < 4; ++i) {
        FlashforgeStatus::Slot sl; sl.id = i + 1; sl.has = i != 3; sl.material = mats[i]; sl.color = cols[i];
        s.slots.push_back(sl);
    }
    s.indep_material = "PLA"; s.indep_color = "#9FD9D3";
    return s;
}

wxWeakRef<PelagicMachineFrame>* g_frame = nullptr;

} // namespace

// ---------------------------------------------------------------------------------------------
void PelagicMachineFrame::show_or_raise(wxWindow* parent, bool account_tab)
{
    if (g_frame && *g_frame) {
        (*g_frame)->Show();
        (*g_frame)->Raise();
        if (account_tab && (*g_frame)->m_view)
            (*g_frame)->m_view->show_account_tab();
        return;
    }
    auto* f = new PelagicMachineFrame(parent);
    delete g_frame;
    g_frame = new wxWeakRef<PelagicMachineFrame>(f);
    if (account_tab)
        f->m_view->show_account_tab();
    f->Show();
}

PelagicMachineFrame::PelagicMachineFrame(wxWindow* parent)
    : wxFrame(parent, wxID_ANY, PT("Pelagic — Máquina Flashforge"), wxDefaultPosition, wxSize(1200, 730),
              wxDEFAULT_FRAME_STYLE | wxFRAME_FLOAT_ON_PARENT)
{
    auto* v = new wxBoxSizer(wxVERTICAL);
    m_view  = new PelagicMachineView(this);
    v->Add(m_view, 1, wxEXPAND);
    SetSizer(v);
    Bind(wxEVT_CLOSE_WINDOW, [this](wxCloseEvent&) { Destroy(); });
    CentreOnParent();
}

void PelagicMachineFrame::tour_select(int page)
{
    if (g_frame && *g_frame && (*g_frame)->m_view)
        (*g_frame)->m_view->show_page(page);
}

static void title_for_page(wxWindow* w, int index)
{
    static const char* names[] = {"Visão geral", "Temperaturas", "Movimento", "Filamentos", "Arquivos", "Conta"};
    if (index < 0 || index > 5) return;
    if (auto* top = wxGetTopLevelParent(w))
        if (auto* f = dynamic_cast<wxTopLevelWindow*>(top))
            f->SetTitle(wxString::FromUTF8("Pelagic — Máquina Flashforge — ") + wxString::FromUTF8(names[index]));
}

// The lock notice only matters on the pages that have locked controls.
void PelagicMachineView::sync_banner()
{
    if (!m_print_banner || !m_book) return;
    const int  pg   = m_book->GetSelection();
    const bool want = m_last_printing && pg >= 0 && pg <= 4;
    const bool info = pg == 5; // Conta: a calm teal strip instead of an empty band
    if (m_print_banner_text) {
        static const char* msgs[] = {"Impressão em andamento — Continuar só fica disponível quando a impressão estiver pausada; Pausar e Cancelar funcionam normalmente.", "Impressão em andamento — as predefinições de temperatura ficam bloqueadas; os ajustes ao vivo continuam disponíveis.",
                                     "Impressão em andamento — o movimento dos eixos e a extrusão ficam bloqueados para não estragar a peça.",
                                     "Impressão em andamento — carregar e descarregar filamento ficam bloqueados.",
                                     "Impressão em andamento — enviar e iniciar arquivos fica bloqueado."};
        if (want) {
            const wxString t = wxString::FromUTF8("\xF0\x9F\x94\x92  ") + wxString::FromUTF8(msgs[pg]);
            if (m_print_banner_text->GetLabel() != t) m_print_banner_text->SetLabel(t);
            m_print_banner_text->SetForegroundColour(ui::kWarn);
        } else if (info) {
            const wxString t = FlashforgeAccount::get().logged_in()
                                      ? PT("Conta conectada — controle e câmera pela nuvem disponíveis de qualquer lugar.")
                                      : PT("Entrar na conta libera o controle e a câmera pela nuvem, de qualquer lugar.");
            if (m_print_banner_text->GetLabel() != t) m_print_banner_text->SetLabel(t);
            m_print_banner_text->SetForegroundColour(ui::kMist);
        }
    }
    const wxColour bg = want ? wxColour(0x3A, 0x2E, 0x12) : (info ? wxColour(0x0B, 0x2B, 0x38) : kAbyss);
    if (m_print_banner->GetBackgroundColour() != bg) {
        m_print_banner->SetBackgroundColour(bg);
        m_print_banner->Refresh();
    }
    if (!want && !info && m_print_banner_text && m_print_banner_text->GetLabel() != " ") m_print_banner_text->SetLabel(" ");
}

void PelagicMachineView::show_page(int index)
{
    if (!m_nav || !m_book) return;
    m_nav->Select(index, false);
    m_book->ChangeSelection(index);
    title_for_page(this, index);
    sync_banner();
}

void PelagicMachineView::show_account_tab()
{
    if (m_nav)
        m_nav->Select(5);
}

PelagicMachineView::PelagicMachineView(wxWindow* parent) : wxPanel(parent), m_timer(this)
{
    build_ui();
    Bind(wxEVT_TIMER, &PelagicMachineView::on_timer, this);
    m_timer.Start(1000);
}

PelagicMachineView::~PelagicMachineView() { m_timer.Stop(); }

std::shared_ptr<FlashforgePrinterAgent> PelagicMachineView::agent() const
{
    auto* na = wxGetApp().getAgent();
    if (!na)
        return nullptr;
    return std::dynamic_pointer_cast<FlashforgePrinterAgent>(na->get_printer_agent());
}

void PelagicMachineView::build_ui()
{
    SetBackgroundColour(kAbyss);
    SetForegroundColour(kFoam);
    auto* root = new wxBoxSizer(wxVERTICAL);

    // Header: machine name on the left, state pill on the right
    auto* head = new wxPanel(this);
    head->SetBackgroundColour(kAbyss);
    auto* hs = new wxBoxSizer(wxHORIZONTAL);
    auto* ht = new wxBoxSizer(wxVERTICAL);
    m_title  = new wxStaticText(head, wxID_ANY, PT("Nenhuma impressora Flashforge conectada"));
    m_title->SetFont(ui::font_of(m_title, 7, true));
    m_title->SetForegroundColour(kFoam);
    m_sub = new wxStaticText(head, wxID_ANY, wxEmptyString);
    m_sub->SetForegroundColour(kMist);
    ht->Add(m_title, 0, wxBOTTOM, 2);
    ht->Add(m_sub, 0);
    m_state = new ui::Pill(head);
    hs->Add(ht, 1, wxALL | wxALIGN_CENTER_VERTICAL, 16);
    hs->Add(m_state, 0, wxRIGHT | wxALIGN_CENTER_VERTICAL, 16);
    head->SetSizer(hs);
    root->Add(head, 0, wxEXPAND);
    {
        auto* bn = new wxPanel(this);
        bn->SetBackgroundColour(wxColour(0x3A, 0x2E, 0x12));
        auto* bs = new wxBoxSizer(wxHORIZONTAL);
        auto* bt = new wxStaticText(bn, wxID_ANY, PT("Impressão em andamento — movimento, predefinições de temperatura, carga de filamento e envio de arquivos ficam bloqueados."));
        bt->SetForegroundColour(ui::kWarn);
        bs->Add(bt, 1, wxALL | wxALIGN_CENTER_VERTICAL, 10);
        bn->SetSizer(bs);
        m_print_banner = bn;
        m_print_banner_text = bt;
        root->Add(bn, 0, wxEXPAND | wxLEFT | wxRIGHT, 8);
        bt->SetLabel(wxString::FromUTF8(" "));
        bn->SetBackgroundColour(kAbyss); // idle: same colour as the page, but keeps its height so tabs do not jump
    }

    // Side navigation + pages
    auto* body = new wxBoxSizer(wxHORIZONTAL);
    m_nav = new ui::Nav(this);
    for (const char* l : {"Visão geral", "Temperaturas e ajustes", "Movimento", "Filamentos (IFS)", "Arquivos", "Conta"})
        m_nav->Add(PT(l));
    m_nav->SetMinSize(wxSize(FromDIP(230), -1));
    body->Add(m_nav, 0, wxEXPAND | wxLEFT, 8);

    m_book = new wxSimplebook(this);
    m_book->SetBackgroundColour(kAbyss);
    m_book->AddPage(build_overview_page(m_book), wxEmptyString);
    m_book->AddPage(build_temps_page(m_book), wxEmptyString);
    m_book->AddPage(build_motion_page(m_book), wxEmptyString);
    m_book->AddPage(build_material_page(m_book), wxEmptyString);
    m_book->AddPage(build_files_page(m_book), wxEmptyString);
    m_book->AddPage(new PelagicAccountPanel(m_book), wxEmptyString);
    body->Add(m_book, 1, wxEXPAND);
    m_nav->Bind(wxEVT_LISTBOX, [this](wxCommandEvent& e) {
        m_book->ChangeSelection(e.GetInt());
        sync_banner();
        title_for_page(this, e.GetInt());
        if (auto* c = wxGetApp().app_config)
            c->set("pelagic_machine_page", std::to_string(e.GetInt()));
        if (e.GetInt() == 4 && m_files && m_files->GetItemCount() == 0)
            reload_files();
    });
    root->Add(body, 1, wxEXPAND);
    if (auto* c = wxGetApp().app_config) { // reopen on the page used last time
        const int pg = std::atoi(c->get("pelagic_machine_page").c_str());
        if (pg > 0 && pg < 6) {
            m_nav->Select(pg, false);
            m_book->ChangeSelection(pg);
        }
    }

    m_note = new wxStaticText(this, wxID_ANY, wxEmptyString);
    m_note->SetForegroundColour(kMist);
    root->Add(m_note, 0, wxLEFT | wxRIGHT | wxBOTTOM, 14);
    SetSizer(root);
}

static void style_page(wxPanel* p)
{
    p->SetBackgroundColour(kAbyss);
    p->SetForegroundColour(kFoam);
}

wxPanel* PelagicMachineView::build_overview_page(wxWindow* parent)
{
    auto* p = new wxScrolledWindow(parent);
    p->SetScrollRate(0, 12);
    style_page(p);
    auto* h = new wxBoxSizer(wxHORIZONTAL);

    auto caption = [](wxWindow* par, const wxString& t) {
        auto* c = new wxStaticText(par, wxID_ANY, t);
        c->SetFont(ui::font_of(c, -1, true));
        c->SetForegroundColour(kTide);
        return c;
    };

    // Left: live camera
    auto* cam_card = ui::make_card(p);
    auto* cs       = new wxBoxSizer(wxVERTICAL);
    m_camera       = new PelagicCameraPanel(cam_card);
    cs->Add(m_camera, 1, wxEXPAND | wxALL, 12);
    cam_card->SetSizer(cs);
    auto* left = new wxBoxSizer(wxVERTICAL);
    left->Add(cam_card, 0, wxEXPAND | wxBOTTOM, 12);
    h->Add(left, 1, wxEXPAND | wxALL, 8);

    // Right column
    auto* col = new wxBoxSizer(wxVERTICAL);

    // Current job
    auto* job = ui::make_card(p);
    auto* js  = new wxBoxSizer(wxVERTICAL);
    js->Add(caption(job, PT("TRABALHO ATUAL")), 0, wxBOTTOM, 6);
    m_job = new wxStaticText(job, wxID_ANY, PT("—"), wxDefaultPosition, wxDefaultSize, wxST_ELLIPSIZE_END);
    m_job->SetFont(ui::font_of(m_job, 2, true));
    m_job->SetForegroundColour(kFoam);
    js->Add(m_job, 0, wxEXPAND | wxBOTTOM, 8);
    m_percent = new wxStaticText(job, wxID_ANY, PT("0%"));
    m_percent->SetFont(ui::font_of(m_percent, 18, true));
    m_percent->SetForegroundColour(kCyan);
    js->Add(m_percent, 0, wxBOTTOM, 4);
    m_progress = new ui::Bar(job);
    m_progress->SetMinSize(wxSize(-1, FromDIP(10)));
    js->Add(m_progress, 0, wxEXPAND | wxBOTTOM, 10);
    m_times  = new wxStaticText(job, wxID_ANY, wxEmptyString);
    m_layers = new wxStaticText(job, wxID_ANY, wxEmptyString);
    m_times->SetForegroundColour(kFoam);
    m_layers->SetForegroundColour(kMist);
    js->Add(m_times, 0, wxBOTTOM, 2);
    js->Add(m_layers, 0, wxBOTTOM, 12);
    auto* row = new wxBoxSizer(wxHORIZONTAL);
    m_pause  = new ui::Button(job, PT("Pausar"));
    m_resume = new ui::Button(job, PT("Continuar"), ui::Button::Primary);
    m_cancel = new ui::Button(job, PT("Cancelar"), ui::Button::Danger);
    m_pause->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { run(PT("Pausar"), [](auto& a) { return a.job_action("pause"); }); });
    m_resume->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { run(PT("Continuar"), [](auto& a) { return a.job_action("continue"); }); });
    m_cancel->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) {
        if (wxMessageBox(PT("Cancelar a impressão em andamento? Isso não pode ser desfeito."), PT("Cancelar impressão"), wxYES_NO | wxICON_WARNING, this) == wxYES)
            run(PT("Cancelar"), [](auto& a) { return a.job_action("cancel"); });
    });
    row->Add(m_pause, 0, wxRIGHT, 8);
    row->Add(m_resume, 0, wxRIGHT, 8);
    row->Add(m_cancel, 0);
    js->Add(row, 0);
    m_extra = new wxStaticText(job, wxID_ANY, wxEmptyString);
    m_extra->SetForegroundColour(ui::kDanger);
    js->Add(m_extra, 0, wxTOP, 8);
    auto* jp = new wxBoxSizer(wxVERTICAL);
    jp->Add(js, 1, wxEXPAND | wxALL, 16);
    job->SetSizer(jp);
    col->Add(job, 0, wxEXPAND | wxBOTTOM, 12);

    // Temperatures
    auto* tc = ui::make_card(p);
    auto* ts = new wxBoxSizer(wxVERTICAL);
    ts->Add(caption(tc, PT("TEMPERATURAS")), 0, wxBOTTOM, 8);
    auto* tiles = new wxBoxSizer(wxHORIZONTAL);
    auto  tile  = [&](const wxString& name, wxStaticText*& value, wxStaticText*& sub) {
        auto* v = new wxBoxSizer(wxVERTICAL);
        auto* n = new wxStaticText(tc, wxID_ANY, name);
        n->SetForegroundColour(kMist);
        value = new wxStaticText(tc, wxID_ANY, PT("—"));
        value->SetFont(ui::font_of(value, 9, true));
        value->SetForegroundColour(kFoam);
        sub = new wxStaticText(tc, wxID_ANY, PT("alvo —"));
        sub->SetForegroundColour(kTide);
        v->Add(n, 0);
        v->Add(value, 0);
        v->Add(sub, 0);
        tiles->Add(v, 1, wxRIGHT, 10);
    };
    tile(PT("Bico"), m_t_nozzle, m_t_nozzle_s);
    tile(PT("Mesa"), m_t_bed, m_t_bed_s);
    tile(PT("Câmara térmica"), m_t_chamber, m_t_chamber_s);
    m_chamber_tile = tiles->GetItem(tiles->GetItemCount() - 1)->GetSizer();
    ts->Add(tiles, 0, wxEXPAND);
    auto* tp = new wxBoxSizer(wxVERTICAL);
    tp->Add(ts, 1, wxEXPAND | wxALL, 16);
    tc->SetSizer(tp);
    col->Add(tc, 0, wxEXPAND | wxBOTTOM, 12);

    // Quick actions (grouped, each explained)
    auto* ac = ui::make_card(p);
    auto* as = new wxBoxSizer(wxVERTICAL);
    as->Add(caption(ac, PT("AÇÕES RÁPIDAS")), 0, wxBOTTOM, 10);
    auto mkbtn = [&](const wxString& label, std::function<int(FlashforgePrinterAgent&)> fn) {
        auto* b = new ui::Button(ac, label, ui::Button::Ghost);
        b->Bind(wxEVT_BUTTON, [this, label, fn](wxCommandEvent&) { run(label, fn); });
        return b;
    };
    auto group = [&](const wxString& title, const wxString& hint, std::vector<wxWindow*> btns) {
        auto* r = new wxBoxSizer(wxHORIZONTAL);
        auto* t = new wxBoxSizer(wxVERTICAL);
        auto* tt = new wxStaticText(ac, wxID_ANY, title);
        tt->SetFont(ui::font_of(tt, 0, true));
        tt->SetForegroundColour(kFoam);
        auto* hh = new wxStaticText(ac, wxID_ANY, hint);
        hh->SetForegroundColour(kMist);
        t->Add(tt, 0);
        t->Add(hh, 0);
        r->Add(t, 1, wxALIGN_CENTER_VERTICAL | wxRIGHT, 12);
        for (auto* b : btns)
            r->Add(b, 0, wxALIGN_CENTER_VERTICAL | wxLEFT, 6);
        as->Add(r, 0, wxEXPAND | wxBOTTOM, 10);
    };
    group(PT("Detecção da mesa"), PT("Checa se a mesa está limpa"),
          {mkbtn(PT("Ligar"), [](auto& a) { return a.plate_detect(true); }),
           mkbtn(PT("Desligar"), [](auto& a) { return a.plate_detect(false); })});
    group(PT("Inspeção da 1ª camada"), PT("Confere a primeira camada"),
          {mkbtn(PT("Ligar"), [](auto& a) { return a.first_layer_detect(true); }),
           mkbtn(PT("Desligar"), [](auto& a) { return a.first_layer_detect(false); })});
    {
        auto* b1 = mkbtn(PT("Liberar a mesa"), [](auto& a) { return a.clear_platform(); });
        auto* b2 = mkbtn(PT("Limpar erro"), [](auto& a) { return a.clear_error(); });
        m_lock_ctrls.push_back(b1); // marking the bed empty or clearing an error mid-print could ruin the job
        m_lock_ctrls.push_back(b2);
        group(PT("Manutenção"), PT("Só com a impressora parada"), {b1, b2});
    }
    auto* ap = new wxBoxSizer(wxVERTICAL);
    ap->Add(as, 1, wxEXPAND | wxALL, 16);
    ac->SetSizer(ap);
    left->Add(ac, 0, wxEXPAND);

    h->Add(col, 1, wxEXPAND | wxTOP | wxBOTTOM | wxRIGHT, 8);
    p->SetSizer(h);
    return p;
}

wxPanel* PelagicMachineView::build_temps_page(wxWindow* parent)
{
    auto* p = new wxScrolledWindow(parent);
    p->SetScrollRate(0, 12);
    style_page(p);
    auto* v = new wxBoxSizer(wxVERTICAL);
    auto* c1  = ui::make_card(p);
    auto* cv1 = new wxBoxSizer(wxVERTICAL);
    cv1->Add(heading(c1, PT("Temperaturas")), 0, wxALL, 10);

    auto* g = new wxFlexGridSizer(4, 8, 14);
    auto  row = [&](const wxString& name, wxStaticText*& now, ui::Stepper*& set, double max, std::function<int(FlashforgePrinterAgent&, double)> apply) {
        g->Add(new wxStaticText(c1, wxID_ANY, name), 0, wxALIGN_CENTER_VERTICAL);
        now = new wxStaticText(c1, wxID_ANY, PT("—"));
        g->Add(now, 0, wxALIGN_CENTER_VERTICAL);
        set = spin(c1, 0, max, 0, 5, 0, wxString::FromUTF8("°C"));
        g->Add(set, 0);
        auto* b = new ui::Button(c1, PT("Definir"));
        auto* s = set;
        b->Bind(wxEVT_BUTTON, [this, name, s, apply](wxCommandEvent&) {
            const double val = s->GetValue();
            run(name, [apply, val](auto& a) { return apply(a, val); });
        });
        g->Add(b, 0);
        if (name == PT("Câmara")) {
            m_chamber_row = {g->GetItem(g->GetItemCount() - 4)->GetWindow(), now, set, b};
        }
    };
    row(PT("Bico"), m_nozzle_now, m_nozzle_set, 320, [](auto& a, double t) { return a.set_temperatures(-1, t, -1); });
    row(PT("Mesa"), m_bed_now, m_bed_set, 130, [](auto& a, double t) { return a.set_temperatures(t, -1, -1); });
    row(PT("Câmara"), m_chamber_now, m_chamber_set, 80, [](auto& a, double t) { return a.set_temperatures(-1, -1, t); });
    cv1->Add(g, 0, wxLEFT | wxRIGHT, 14);

    auto* pcap = new wxStaticText(c1, wxID_ANY, PT("Predefinições (bico / mesa)"));
    pcap->SetForegroundColour(kMist);
    cv1->Add(pcap, 0, wxLEFT | wxTOP, 14);
    auto* presets = new wxBoxSizer(wxHORIZONTAL);
    struct Preset { const char* name; double nozzle, bed; };
    for (const Preset& pr : {Preset{"PLA", 210, 60}, Preset{"PETG", 240, 80}, Preset{"ABS", 260, 100}, Preset{"TPU", 225, 50}, Preset{"Desligar", 0, 0}}) {
        const wxString lbl = pr.nozzle > 0 ? wxString::Format("%s  %.0f° / %.0f°", wxString::FromUTF8(pr.name), pr.nozzle, pr.bed)
                                           : PT("Desligar aquecimento");
        auto* b = new ui::Button(c1, lbl);
        m_lock_ctrls.push_back(b);
        b->Bind(wxEVT_BUTTON, [this, pr](wxCommandEvent&) {
            run(wxString::FromUTF8(pr.name), [pr](auto& a) { return a.set_temperatures(pr.bed, pr.nozzle, -1); });
        });
        presets->Add(b, 0, wxRIGHT, 8);
    }
    cv1->Add(presets, 0, wxALL, 14);

    cv1->AddSpacer(8);
    c1->SetSizer(cv1);

    auto* c2  = ui::make_card(p);
    auto* cv2 = new wxBoxSizer(wxVERTICAL);
    cv2->Add(heading(c2, PT("Ajustes durante a impressão")), 0, wxALL, 10);
    auto* a = new wxFlexGridSizer(3, 8, 14);
    auto  slider = [&](const wxString& name, ui::Slider*& s, int lo, int hi, int val) {
        a->Add(new wxStaticText(c2, wxID_ANY, name, wxDefaultPosition, wxSize(210, -1)), 0, wxALIGN_CENTER_VERTICAL);
        s = new ui::Slider(c2, val, lo, hi);
        a->Add(s, 1, wxEXPAND);
        auto* lbl = new wxStaticText(c2, wxID_ANY, wxString::Format("%d%%  (%d–%d%%)", val, lo, hi), wxDefaultPosition, wxSize(150, -1));
        a->Add(lbl, 0, wxALIGN_CENTER_VERTICAL);
        s->Bind(wxEVT_SLIDER, [s, lbl, lo, hi](wxCommandEvent&) { lbl->SetLabel(wxString::Format("%d%%  (%d–%d%%)", s->GetValue(), lo, hi)); });
    };
    slider(PT("Velocidade"), m_speed, 50, 200, 100);
    slider(PT("Ventoinha de resfriamento"), m_fan_cool, 0, 100, 0);
    slider(PT("Ventoinha auxiliar"), m_fan_aux, 0, 100, 0);
    slider(PT("Ventoinha da câmara"), m_fan_chamber, 0, 100, 0);
    a->Add(new wxStaticText(c2, wxID_ANY, PT("Compensação Z"), wxDefaultPosition, wxSize(210, -1)), 0, wxALIGN_CENTER_VERTICAL);
    m_z_off = spin(c2, -2.0, 2.0, 0.0, 0.01, 2, "mm");
    a->Add(m_z_off, 0);
    a->AddSpacer(1);
    cv2->Add(a, 0, wxLEFT | wxRIGHT, 14);
    auto* apply = new ui::Button(c2, PT("Aplicar ajustes de impressão"), ui::Button::Primary);
    apply->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) {
        const double z = m_z_off->GetValue(), sp = m_speed->GetValue(), fc = m_fan_cool->GetValue(), fa = m_fan_aux->GetValue(),
                     fh = m_fan_chamber->GetValue();
        run(PT("Ajustes"), [=](auto& ag) { return ag.set_print_adjust(true, z, sp, fc, fa, fh); });
    });
    cv2->Add(apply, 0, wxALL, 14);

    cv2->AddSpacer(8);
    c2->SetSizer(cv2);

    auto* c3  = ui::make_card(p);
    auto* cv3 = new wxBoxSizer(wxVERTICAL);
    cv3->Add(heading(c3, PT("Acessórios")), 0, wxALL, 10);
    auto* acc = new wxGridSizer(2, 4, 8, 8);
    auto  chk = [&](const wxString& name, ui::Toggle*& c, std::function<int(FlashforgePrinterAgent&, bool)> fn) {
        c = new ui::Toggle(c3, name);
        auto* cc = c;
        c->Bind(wxEVT_CHECKBOX, [this, name, cc, fn](wxCommandEvent&) {
            if (m_updating_controls)
                return;
            const bool on = cc->GetValue();
            run(name, [fn, on](auto& a) { return fn(a, on); });
        });
        acc->Add(c, 0, wxEXPAND);
    };
    chk(PT("Luz da câmara"), m_light, [](auto& a, bool on) { return a.set_light(on); });
    chk(PT("Filtro de ar interno"), m_fan_int, [](auto& a, bool on) { return a.set_air_filter(on, -1); });
    chk(PT("Filtro de ar externo"), m_fan_ext, [](auto& a, bool on) { return a.set_air_filter(-1, on); });
    chk(PT("Ventoinha de limpeza"), m_fan_clear, [](auto& a, bool on) { return a.set_clear_fan(on); });
    cv3->Add(acc, 0, wxEXPAND | wxLEFT | wxRIGHT, 14);
    m_ambient = new wxStaticText(c3, wxID_ANY, wxEmptyString);
    m_ambient->SetForegroundColour(kMist);
    cv3->Add(m_ambient, 0, wxALL, 14);
    cv3->AddSpacer(8);
    c3->SetSizer(cv3);
    v->AddSpacer(6);
    v->Add(c1, 0, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, 12);
    v->Add(c2, 0, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, 12);
    v->Add(c3, 0, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, 12);

    p->SetSizer(v);
    return p;
}

wxPanel* PelagicMachineView::build_motion_page(wxWindow* parent)
{
    auto* p = new wxScrolledWindow(parent);
    p->SetScrollRate(0, 12);
    style_page(p);
    auto* v = new wxBoxSizer(wxVERTICAL);
    auto* c1  = ui::make_card(p);
    auto* cv1 = new wxBoxSizer(wxVERTICAL);
    cv1->Add(heading(c1, PT("Movimento dos eixos")), 0, wxALL, 10);
    auto* top = new wxBoxSizer(wxHORIZONTAL);
    top->Add(new wxStaticText(c1, wxID_ANY, PT("Passo (mm)")), 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 10);
    for (const char* sv : {"0.1", "1", "10", "50"}) {
        auto* chip = new ui::Button(c1, sv, std::string(sv) == "10" ? ui::Button::Primary : ui::Button::Ghost);
        const double val = std::atof(sv);
        chip->Bind(wxEVT_BUTTON, [this, chip, val](wxCommandEvent&) {
            m_step_mm = val;
            for (auto* c : m_step_chips)
                c->SetKind(c == chip ? ui::Button::Primary : ui::Button::Ghost);
            set_note(wxString::Format(PT("Passo: %g mm"), val));
        });
        m_step_chips.push_back(chip);
        m_lock_ctrls.push_back(chip);
        top->Add(chip, 0, wxRIGHT, 6);
    }
    cv1->Add(top, 0, wxLEFT | wxRIGHT | wxBOTTOM, 14);

    // Pad: a cross for X/Y with "origem" in the centre, and a separate column for Z
    auto* g = new wxFlexGridSizer(5, FromDIP(8), FromDIP(8));
    auto  move = [&](const wxString& label, const char* axis, int sign) -> ui::Button* {
        auto* b = new ui::Button(c1, label);
        b->SetMinSize(wxSize(FromDIP(92), FromDIP(56)));
        b->Bind(wxEVT_BUTTON, [this, label, axis, sign](wxCommandEvent&) {
            const double step = m_step_mm;
            const std::string ax = axis;
            run(label, [ax, sign, step](auto& a) { return a.move_axis(ax, sign * step); });
        });
        m_motion_btns.push_back(b);
        return b;
    };
    auto* home = new ui::Button(c1, PT("Origem"));
    home->SetMinSize(wxSize(FromDIP(92), FromDIP(56)));
    home->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { run(PT("Origem"), [](auto& a) { return a.home_all(); }); });
    m_lock_ctrls.push_back(home);
    auto gap = [&]() { g->AddSpacer(1); };
    gap();                       g->Add(move("Y +", "y", +1));  gap(); g->AddSpacer(FromDIP(16)); g->Add(move("Z +", "z", +1));
    g->Add(move("X −", "x", -1)); g->Add(home);                  g->Add(move("X +", "x", +1)); gap(); gap();
    gap();                       g->Add(move("Y −", "y", -1));  gap(); gap(); g->Add(move("Z −", "z", -1));
    cv1->Add(g, 0, wxLEFT | wxRIGHT | wxBOTTOM, 18);
    auto* hint = new wxStaticText(c1, wxID_ANY, PT("Origem leva todos os eixos ao ponto zero. Z + afasta o bico da mesa."));
    hint->SetForegroundColour(kMist);
    cv1->Add(hint, 0, wxLEFT | wxRIGHT | wxBOTTOM, 18);

    cv1->AddSpacer(8);
    c1->SetSizer(cv1);
    auto* c2  = ui::make_card(p);
    auto* cv2 = new wxBoxSizer(wxVERTICAL);
    cv2->Add(heading(c2, PT("Extrusora")), 0, wxALL, 10);
    auto* e = new wxBoxSizer(wxHORIZONTAL);
    e->Add(new wxStaticText(c2, wxID_ANY, PT("Comprimento (mm)")), 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 8);
    m_extrude_len = spin(c2, 1, 200, 10, 5);
    e->Add(m_extrude_len, 0, wxRIGHT, 14);
    m_lock_ctrls.push_back(m_extrude_len);
    auto* ex = new ui::Button(c2, PT("Extrudir"));
    auto* rt = new ui::Button(c2, PT("Retrair"));
    ex->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { const double l = m_extrude_len->GetValue(); run(PT("Extrudir"), [l](auto& a) { return a.extrude(l); }); });
    rt->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { const double l = m_extrude_len->GetValue(); run(PT("Retrair"), [l](auto& a) { return a.extrude(-l); }); });
    auto* e2 = new wxBoxSizer(wxHORIZONTAL);
    e2->Add(ex, 0, wxRIGHT, 8);
    e2->Add(rt, 0);
    m_motion_btns.push_back(ex);
    m_motion_btns.push_back(rt);
    cv2->Add(e, 0, wxLEFT | wxRIGHT | wxBOTTOM, 14);
    cv2->Add(e2, 0, wxLEFT | wxRIGHT, 14);
    cv2->AddSpacer(8);
    c2->SetSizer(cv2);
    auto* row = new wxBoxSizer(wxHORIZONTAL);
    row->Add(c1, 0, wxEXPAND | wxRIGHT, 12);
    row->Add(c2, 1, wxEXPAND);
    v->Add(row, 0, wxEXPAND | wxALL, 12);
    p->SetSizer(v);
    return p;
}

wxPanel* PelagicMachineView::build_material_page(wxWindow* parent)
{
    auto* p = new wxScrolledWindow(parent);
    p->SetScrollRate(0, 12);
    style_page(p);
    auto* v = new wxBoxSizer(wxVERTICAL);
    v->Add(heading(p, PT("Estação de filamentos (IFS)")), 0, wxALL, 10);
    m_slots_panel = new wxPanel(p);
    m_slots_panel->SetBackgroundColour(kAbyss);
    m_slots_panel->SetSizer(new wxBoxSizer(wxVERTICAL));
    m_slots_panel->SetMinSize(wxSize(FromDIP(680), -1));
    v->Add(m_slots_panel, 0, wxEXPAND | wxLEFT | wxRIGHT, 14);
    v->Add(heading(p, PT("Carretel independente")), 0, wxALL, 10);
    auto* icard = ui::make_card(p);
    icard->SetMinSize(wxSize(FromDIP(680), -1));
    auto* r = new wxBoxSizer(wxHORIZONTAL);
    auto* swo = new wxPanel(icard, wxID_ANY, wxDefaultPosition, wxSize(30, 30));
    swo->SetBackgroundColour(kTide);
    m_indep_sw = new wxPanel(swo, wxID_ANY, wxPoint(2, 2), wxSize(26, 26));
    m_indep_sw->SetBackgroundColour(ui::kCard);
    r->Add(swo, 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 10);
    auto* colv = new wxBoxSizer(wxVERTICAL);
    m_indep_label = new wxStaticText(icard, wxID_ANY, PT("—"));
    m_indep_label->SetForegroundColour(kFoam);
    m_indep_label->SetFont(ui::font_of(m_indep_label, 1, true));
    auto* isub = new wxStaticText(icard, wxID_ANY, PT("Carretel externo, sem passar pela estação"));
    isub->SetForegroundColour(kMist);
    colv->Add(m_indep_label, 0);
    colv->Add(isub, 0);
    r->Add(colv, 1, wxALIGN_CENTER_VERTICAL);
    auto* l = new ui::Button(icard, PT("Carregar"));
    auto* u = new ui::Button(icard, PT("Descarregar"));
    auto* c = new ui::Button(icard, PT("Editar…"));
    l->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { run(PT("Carregar"), [](auto& a) { return a.indep_load(false); }); });
    u->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { run(PT("Descarregar"), [](auto& a) { return a.indep_load(true); }); });
    c->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { edit_independent(wxString::FromUTF8(m_last.indep_material), wxString::FromUTF8(m_last.indep_color)); });
    m_lock_ctrls.push_back(l);
    m_lock_ctrls.push_back(u);
    r->Add(l, 0, wxRIGHT, 6);
    r->Add(u, 0, wxRIGHT, 6);
    r->Add(c, 0);
    auto* ipad = new wxBoxSizer(wxVERTICAL);
    ipad->Add(r, 0, wxEXPAND | wxALL, 10);
    icard->SetSizer(ipad);
    v->Add(icard, 0, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, 14);
    p->SetSizer(v);
    return p;
}

wxPanel* PelagicMachineView::build_files_page(wxWindow* parent)
{
    auto* p = new wxScrolledWindow(parent);
    p->SetScrollRate(0, 12);
    style_page(p);
    auto* v = new wxBoxSizer(wxVERTICAL);
    v->Add(heading(p, PT("Arquivos na impressora")), 0, wxALL, 10);
    m_files = new wxListCtrl(p, wxID_ANY, wxDefaultPosition, wxSize(-1, 150), wxLC_REPORT | wxLC_SINGLE_SEL | wxLC_NO_HEADER);
    m_files->SetBackgroundColour(ui::kCard);
    m_files->SetForegroundColour(kFoam);
    m_files->AppendColumn(PT("Nome"), wxLIST_FORMAT_LEFT, 380);
    m_files->AppendColumn(PT("Tempo"), wxLIST_FORMAT_LEFT, 90);
    m_files->AppendColumn(PT("Peso (g)"), wxLIST_FORMAT_LEFT, 80);
    m_files->AppendColumn(PT("IFS"), wxLIST_FORMAT_LEFT, 60);
    {
        auto* hd = new wxStaticText(p, wxID_ANY, PT("Nome                                                                                          Tempo          Peso (g)     IFS"));
        hd->SetForegroundColour(kTide);
        v->Add(hd, 0, wxLEFT | wxRIGHT | wxBOTTOM, 18);
        m_files_hdr = hd;
    }
    v->Add(m_files, 0, wxEXPAND | wxLEFT | wxRIGHT, 14);
    {   // empty state: illustration + message instead of a bare table
        m_files_empty = ui::make_card(p);
        auto* eh = new wxBoxSizer(wxHORIZONTAL);
        eh->Add(new ui::Illustration(m_files_empty, ui::Illustration::FolderKind, 96), 0, wxALL | wxALIGN_CENTER_VERTICAL, 14);
        auto* et = new wxBoxSizer(wxVERTICAL);
        auto* t1 = m_files_empty_title = new wxStaticText(m_files_empty, wxID_ANY, PT("Nenhum arquivo na impressora"));
        t1->SetFont(ui::font_of(t1, 2, true));
        t1->SetForegroundColour(kFoam);
        auto* t2 = m_files_empty_text = new wxStaticText(m_files_empty, wxID_ANY, PT("Envie um projeto fatiado pelo Pelagic ou clique em Atualizar lista."));
        t2->SetForegroundColour(ui::kMist);
        et->Add(t1, 0, wxBOTTOM, 4);
        et->Add(t2, 0);
        eh->Add(et, 1, wxALIGN_CENTER_VERTICAL | wxRIGHT, 14);
        m_files_empty->SetBackgroundColour(ui::kCard);
        m_files_empty->SetSizer(eh);
        v->Add(m_files_empty, 0, wxEXPAND | wxLEFT | wxRIGHT, 14);
        m_files->Hide();
        if (m_files_hdr) m_files_hdr->Hide();
    }
    auto* oc = ui::make_card(p);
    m_files_opts = oc;
    auto* ov = new wxBoxSizer(wxVERTICAL);
    auto* ot = new wxStaticText(oc, wxID_ANY, PT("OPÇÕES AO IMPRIMIR"));
    ot->SetForegroundColour(kMist);
    ov->Add(ot, 0, wxALL, 12);
    auto* opts = new wxBoxSizer(wxHORIZONTAL);
    m_opt_level     = new ui::Toggle(oc, PT("Nivelar antes"));
    m_opt_flow      = new ui::Toggle(oc, PT("Calibrar fluxo"));
    m_opt_first     = new ui::Toggle(oc, PT("Inspecionar 1ª camada"));
    m_opt_timelapse = new ui::Toggle(oc, "Time-lapse");
    m_opt_level->SetValue(true);
    for (auto* c : {m_opt_level, m_opt_flow, m_opt_first, m_opt_timelapse}) {
        opts->Add(c, 0, wxRIGHT, 14);
        m_lock_ctrls.push_back(c);
    }
    ov->Add(opts, 0, wxLEFT | wxRIGHT | wxBOTTOM, 14);
    oc->SetSizer(ov);
    v->Add(oc, 0, wxEXPAND | wxALL, 14);
    v->AddSpacer(8);
    auto* row = new wxBoxSizer(wxHORIZONTAL);
    auto* refresh = new ui::Button(p, PT("Atualizar lista"));
    m_files_refresh = refresh;
    auto* start   = new ui::Button(p, PT("Imprimir selecionado…"), ui::Button::Primary);
    m_start_btn   = start;
    refresh->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { reload_files(); });
    start->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { start_selected_file(); });
    row->Add(refresh, 0, wxRIGHT, 8);
    row->Add(start, 0);
    v->Add(row, 0, wxLEFT | wxRIGHT | wxBOTTOM, 14);
    p->SetSizer(v);
    return p;
}

// ---------------------------------------------------------------------------------------------
void PelagicMachineView::set_note(const wxString& text)
{
    if (m_note)
        m_note->SetLabel(text);
}

void PelagicMachineView::run(const wxString& what, std::function<int(FlashforgePrinterAgent&)> fn)
{
    auto ag = agent();
    if (!ag || !ag->is_connected()) {
        set_note(PT("Sem conexão: selecione a impressora Flashforge e conecte (aba Dispositivo)."));
        return;
    }
    set_note(what + PT("…"));
    wxWeakRef<PelagicMachineView> self(this);
    ag->post_task([ag, fn, what, self]() {
        const int rc = fn(*ag);
        wxTheApp->CallAfter([self, what, rc]() {
            if (self)
                self->set_note(rc == 0 ? what + PT(": ok") : what + PT(": a impressora recusou ou não respondeu"));
        });
    });
}

void PelagicMachineView::on_timer(wxTimerEvent&)
{
    if (demo_mode()) {
        refresh_from(demo_status(), true);
        if (m_camera)
            m_camera->update(FlashforgeStatus{}, nullptr, true);
        return;
    }
    auto ag = agent();
    if (!ag) {
        refresh_from(FlashforgeStatus{}, false);
        if (m_camera)
            m_camera->update(FlashforgeStatus{}, nullptr, false);
        return;
    }
    const FlashforgeStatus st = ag->status();
    refresh_from(st, ag->is_connected());
    if (m_camera)
        m_camera->update(st, ag, ag->is_connected());
}

void PelagicMachineView::refresh_from(const FlashforgeStatus& s, bool connected)
{
    m_last = s;
    if (!connected || !s.valid) {
        std::string why = FlashforgePrinterAgent::plugin_available() ? std::string() : FlashforgePrinterAgent::plugin_error();
        m_title->SetLabel(PT("Nenhuma impressora Flashforge conectada"));
        m_sub->SetLabel(why.empty() ? PT("Selecione um perfil Flashforge, informe IP, número de série e código de acesso, e conecte pela aba Dispositivo.")
                                    : wxString::FromUTF8(why));
        m_state->Set(wxEmptyString, kMist);
        return;
    }
    m_title->SetLabel(wxString::FromUTF8(s.name.empty() ? s.model_pid_hex : s.name));
    m_sub->SetLabel(wxString::Format(PT("ID %s  •  firmware %s  •  %s"), wxString::FromUTF8(s.model_pid_hex), wxString::FromUTF8(s.firmware), wxString::FromUTF8(s.ip)));
    m_state->Set(state_text(s.status), state_colour(s.status));

    m_job->SetLabel(s.file_name.empty() ? PT("Nenhum trabalho") : wxString::FromUTF8(s.file_name));
    m_progress->SetValue(static_cast<int>(std::lround(s.progress * 100)));
    m_percent->SetLabel(wxString::Format("%.0f%%", s.progress * 100));
    m_times->SetLabel(PT("Decorrido ") + hms(s.print_seconds) + PT("   •   Restante ") + hms(s.estimated_seconds - s.print_seconds));
    m_layers->SetLabel(wxString::Format(PT("Camada %d / %d   •   preench. %.0f%%   •   %.0f mm/s"), s.layer, s.target_layer, s.fill_percent, s.speed_now));

    const bool printing = s.is_printing();
    m_pause->Enable(s.status == "printing");
    m_resume->Enable(s.is_paused());
    m_cancel->Enable(printing);
    std::string extra = "Falha: " + s.error_code;
    m_extra->SetLabel(s.error_code.empty() || s.error_code == "0" ? wxString() : wxString::FromUTF8(extra));

    m_t_nozzle->SetLabel(wxString::Format(PT("%.0f °C"), s.nozzle));
    m_t_nozzle_s->SetLabel(wxString::Format(PT("alvo %.0f °C"), s.nozzle_target));
    m_t_bed->SetLabel(wxString::Format(PT("%.0f °C"), s.bed));
    m_t_bed_s->SetLabel(wxString::Format(PT("alvo %.0f °C"), s.bed_target));
    if (m_chamber_tile && m_chamber_tile->IsShown(size_t(0)) != temp_ok(s.chamber)) {
        m_chamber_tile->ShowItems(temp_ok(s.chamber));
        m_t_chamber->GetParent()->Layout();
    }
    m_t_chamber->SetLabel(temp_ok(s.chamber) ? wxString::Format(PT("%.0f °C"), s.chamber) : PT("—"));
    m_t_chamber_s->SetLabel(temp_ok(s.chamber) ? wxString::Format(PT("alvo %.0f °C"), s.chamber_target) : PT("sem sensor"));
    m_nozzle_now->SetLabel(wxString::Format(PT("%.0f °C · alvo %.0f °C"), s.nozzle, s.nozzle_target));
    m_bed_now->SetLabel(wxString::Format(PT("%.0f °C · alvo %.0f °C"), s.bed, s.bed_target));
    m_chamber_now->SetLabel(temp_ok(s.chamber) ? wxString::Format(PT("%.0f °C · alvo %.0f °C"), s.chamber, s.chamber_target) : PT("sem sensor"));

    m_updating_controls = true;
    m_light->SetValue(s.light_on);
    m_fan_int->SetValue(s.internal_fan_on);
    m_fan_ext->SetValue(s.external_fan_on);
    m_fan_clear->SetValue(s.clear_fan_on);
    m_updating_controls = false;
    m_ambient->SetLabel(wxString::Format(PT("Porta: %s   •   TVOC %.2f   •   espaço livre %.1f GB   •   horas impressas %.1f h   •   auto-desligar: %s"),
                                         s.door_open ? PT("aberta") : PT("fechada"), s.tvoc, s.disk_free_gb, s.total_print_minutes / 60.0,
                                         s.auto_shutdown ? PT("ligado") : PT("desligado")));
    if (s.nozzle_target != m_seen_nozzle_t) { m_seen_nozzle_t = s.nozzle_target; m_nozzle_set->SetValue(s.nozzle_target); }
    if (s.bed_target != m_seen_bed_t) { m_seen_bed_t = s.bed_target; m_bed_set->SetValue(s.bed_target); }
    if (s.chamber_target != m_seen_chamber_t) { m_seen_chamber_t = s.chamber_target; m_chamber_set->SetValue(temp_ok(s.chamber) ? s.chamber_target : 0); }
    for (auto* b : m_motion_btns)
        b->Enable(!printing);
    if (m_start_btn) m_start_btn->Enable(!printing);
    if (m_files_empty_text) {
        const wxString t = printing ? PT("A impressora está imprimindo e não lista os arquivos agora. O envio libera quando a impressão terminar.")
                                    : PT("Envie um projeto fatiado pelo Pelagic ou clique em Atualizar lista.");
        const wxString ti = printing ? PT("Lista indisponível durante a impressão") : PT("Nenhum arquivo na impressora");
        if (m_files_empty_title && m_files_empty_title->GetLabel() != ti) m_files_empty_title->SetLabel(ti);
        if (m_files_empty_text->GetLabel() != t) { m_files_empty_text->SetLabel(t); m_files_empty->Layout(); }
        if (m_files_refresh) m_files_refresh->Enable(!printing);
    }
    if (m_files_empty && m_files) {
        const bool empty = m_files->GetItemCount() == 0;
        if (m_files_opts && m_files_opts->IsShown() == empty) {
            m_files_opts->Show(!empty);
            if (m_start_btn) m_start_btn->Show(!empty);
            m_files_opts->GetParent()->Layout();
        }
        if (m_files_empty->IsShown() != empty) {
            m_files_empty->Show(empty);
            m_files->Show(!empty);
            if (m_files_hdr) m_files_hdr->Show(!empty);
            m_files->GetParent()->Layout();
        }
    }
    for (auto* w : m_chamber_row)
        w->Show(temp_ok(s.chamber));
    if (m_chamber_row.size() && m_chamber_row[0]->GetContainingSizer()) m_chamber_row[0]->GetParent()->Layout();
    for (auto* w : m_lock_ctrls) {
        w->Enable(!printing);
        w->SetToolTip(printing ? PT("Bloqueado durante a impressão") : wxString());
    }
    m_last_printing = printing;
    sync_banner();
    refresh_slots(s);
}

void PelagicMachineView::refresh_slots(const FlashforgeStatus& s)
{
    std::string sig = std::string(s.has_station ? "S" : "N") + (s.is_printing() ? "P" : "I");
    for (const auto& sl : s.slots)
        sig += "|" + std::to_string(sl.id) + sl.material + sl.color + (sl.has ? "1" : "0");
    sig += "|c" + std::to_string(s.station_current) + "a" + std::to_string(s.station_action) + "." + std::to_string(s.station_step);
    if (sig != m_slots_signature) {
        m_slots_signature = sig;
        auto* sz = m_slots_panel->GetSizer();
        sz->Clear(true);
        if (!s.has_station) {
            auto* t = new wxStaticText(m_slots_panel, wxID_ANY, PT("Esta impressora não tem estação de filamentos."));
            t->SetForegroundColour(kMist);
            sz->Add(t, 0, wxBOTTOM, 6);
        }
        for (const auto& sl : s.slots) {
            auto* card = ui::make_card(m_slots_panel);
            auto* row = new wxBoxSizer(wxHORIZONTAL);
            auto* sw  = new wxPanel(card, wxID_ANY, wxDefaultPosition, wxSize(30, 30));
            sw->SetBackgroundColour(kTide);
            auto* swi = new wxPanel(sw, wxID_ANY, wxPoint(2, 2), wxSize(26, 26));
            swi->SetBackgroundColour(sl.has ? parse_color(sl.color) : ui::kCard);
            row->Add(sw, 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 10);
            auto* colv = new wxBoxSizer(wxVERTICAL);
            auto* t = new wxStaticText(card, wxID_ANY,
                                       wxString::Format(PT("Slot %d  %s"), sl.id, wxString::FromUTF8(sl.has && !sl.material.empty() ? sl.material : std::string())));
            t->SetForegroundColour(kFoam);
            t->SetFont(ui::font_of(t, 1, true));
            const bool in_use = sl.id == s.station_current;
            auto* st = new wxStaticText(card, wxID_ANY, in_use ? PT("● em uso") : (sl.has ? PT("com filamento") : PT("vazio — insira um filamento")));
            st->SetForegroundColour(in_use ? kCyan : (sl.has ? kMist : kTide));
            colv->Add(t, 0);
            colv->Add(st, 0);
            row->Add(colv, 1, wxALIGN_CENTER_VERTICAL);
            auto* l = new ui::Button(card, PT("Carregar"));
            auto* u = new ui::Button(card, PT("Descarregar"));
            auto* e = new ui::Button(card, PT("Editar…"));
            l->Enable(!s.is_printing());
            u->Enable(!s.is_printing());
            const int id = sl.id;
            const wxString mat = wxString::FromUTF8(sl.material), col = wxString::FromUTF8(sl.color);
            l->Bind(wxEVT_BUTTON, [this, id](wxCommandEvent&) { run(PT("Carregar"), [id](auto& a) { return a.station_load(id, false); }); });
            u->Bind(wxEVT_BUTTON, [this, id](wxCommandEvent&) { run(PT("Descarregar"), [id](auto& a) { return a.station_load(id, true); }); });
            e->Bind(wxEVT_BUTTON, [this, id, mat, col](wxCommandEvent&) { edit_slot(id, mat, col); });
            row->Add(l, 0, wxRIGHT, 6);
            row->Add(u, 0, wxRIGHT, 6);
            row->Add(e, 0);
            auto* pad = new wxBoxSizer(wxVERTICAL);
            pad->Add(row, 0, wxEXPAND | wxALL, 10);
            card->SetSizer(pad);
            sz->Add(card, 0, wxEXPAND | wxBOTTOM, 8);
        }
        m_slots_panel->Layout();
        m_slots_panel->GetParent()->Layout();
    }
    m_indep_label->SetLabel(s.indep_material.empty() ? PT("Carretel independente: vazio") : wxString::FromUTF8(s.indep_material));
    m_indep_sw->SetBackgroundColour(s.indep_material.empty() ? ui::kCard : parse_color(s.indep_color));
    m_indep_sw->Refresh();
}

void PelagicMachineView::edit_slot(int slot_id, const wxString& material, const wxString& color)
{
    wxString m = material, c = color;
    if (edit_material_dialog(this, wxString::Format(PT("Slot %d"), slot_id), m, c)) {
        const std::string ms = std::string(m.ToUTF8().data()), cs = std::string(c.ToUTF8().data());
        run(PT("Configurar slot"), [slot_id, ms, cs](auto& a) { return a.station_configure(slot_id, ms, cs); });
    }
}

void PelagicMachineView::edit_independent(const wxString& material, const wxString& color)
{
    wxString m = material, c = color;
    if (edit_material_dialog(this, PT("Carretel independente"), m, c)) {
        const std::string ms = std::string(m.ToUTF8().data()), cs = std::string(c.ToUTF8().data());
        run(PT("Configurar carretel"), [ms, cs](auto& a) { return a.indep_configure(ms, cs); });
    }
}

void PelagicMachineView::reload_files()
{
    if (demo_mode()) {
        m_file_infos.clear();
        m_files->DeleteAllItems();
        const char* names[] = {"Chaveiro Pelagic 5cm - 24 un.3mf", "Suporte de celular.3mf", "Engrenagem PETG.3mf", "Vaso espiral - seda.3mf"};
        const double secs[] = {6288, 2760, 4980, 9120}, grams[] = {118.4, 22.6, 61.0, 143.2};
        for (int i = 0; i < 4; ++i) {
            FlashforgeFileInfo f; f.name = names[i]; f.seconds = secs[i]; f.weight_g = grams[i]; f.uses_station = i % 2 == 0;
            m_file_infos.push_back(f);
            long idx = m_files->InsertItem(i, wxString::FromUTF8(f.name));
            m_files->SetItem(idx, 1, hms(f.seconds));
            m_files->SetItem(idx, 2, wxString::Format("%.1f", f.weight_g));
            m_files->SetItem(idx, 3, f.uses_station ? PT("sim") : PT("não"));
        }
        set_note(PT("4 arquivos (demonstração)"));
        return;
    }
    auto ag = agent();
    if (!ag || !ag->is_connected()) {
        set_note(PT("Sem conexão."));
        return;
    }
    set_note(PT("Lendo arquivos…"));
    wxWeakRef<PelagicMachineView> self(this);
    ag->post_task([ag, self]() {
        auto list = std::make_shared<std::vector<FlashforgeFileInfo>>();
        const int rc = ag->list_files(*list);
        wxTheApp->CallAfter([self, list, rc]() {
            if (!self)
                return;
            if (rc != 0) {
                self->set_note(PT("Não consegui ler a lista de arquivos."));
                return;
            }
            self->m_file_infos = *list;
            self->m_files->DeleteAllItems();
            for (size_t i = 0; i < list->size(); ++i) {
                const auto& f = (*list)[i];
                long idx = self->m_files->InsertItem(static_cast<long>(i), wxString::FromUTF8(f.name));
                self->m_files->SetItem(idx, 1, hms(f.seconds));
                self->m_files->SetItem(idx, 2, wxString::Format("%.1f", f.weight_g));
                self->m_files->SetItem(idx, 3, f.uses_station ? PT("sim") : PT("não"));
            }
            self->set_note(list->empty() ? PT("Nenhum arquivo encontrado na impressora.") : wxString::Format(PT("%zu arquivos"), list->size()));
        });
    });
}

void PelagicMachineView::start_selected_file()
{
    const long sel = m_files->GetNextItem(-1, wxLIST_NEXT_ALL, wxLIST_STATE_SELECTED);
    if (sel < 0 || sel >= static_cast<long>(m_file_infos.size())) {
        set_note(PT("Selecione um arquivo."));
        return;
    }
    const auto& f = m_file_infos[sel];
    wxString    msg = wxString::Format(PT("Iniciar a impressão de “%s” agora?\n\nTempo estimado %s, %.1f g."), wxString::FromUTF8(f.name),
                                       hms(f.seconds), f.weight_g);
    if (f.uses_station && !f.tools.empty()) {
        msg += PT("\n\nFilamentos (ferramenta → slot):");
        for (const auto& t : f.tools)
            msg += wxString::Format(PT("\n  T%d → %d  (%s)"), t.tool_id, t.slot_id > 0 ? t.slot_id : t.tool_id + 1, wxString::FromUTF8(t.material));
    }
    if (wxMessageBox(msg, PT("Iniciar impressão"), wxYES_NO | wxICON_QUESTION, this) != wxYES)
        return;

    FlashforgePrinterAgent::StartOptions opt;
    opt.leveling               = m_opt_level->GetValue();
    opt.flow_cali              = m_opt_flow->GetValue();
    opt.first_layer_inspection = m_opt_first->GetValue();
    opt.timelapse              = m_opt_timelapse->GetValue();
    opt.use_station            = f.uses_station;
    for (const auto& t : f.tools)
        opt.tool_to_slot.push_back({t.tool_id, t.slot_id > 0 ? t.slot_id : t.tool_id + 1});
    const std::string name = f.name;
    run(PT("Iniciar impressão"), [name, opt](auto& a) { return a.start_stored_file(name, opt); });
}

}} // namespace Slic3r::GUI
