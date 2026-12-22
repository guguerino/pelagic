#include "PelagicRemote.hpp"

#include "GUI_App.hpp"
#include "I18N.hpp"
#include "PelagicUi.hpp"

#include <wx/sizer.h>
#include <wx/stattext.h>
#include <wx/msgdlg.h>

#include <wx/utils.h>
#include <wx/datetime.h>
#include <thread>

namespace Slic3r { namespace GUI {
namespace ui = pelagic_ui;
using ui::kAbyss; using ui::kCard; using ui::kFoam; using ui::kMist; using ui::kTide; using ui::kCyan;

static wxString U(const char* s) { return wxString::FromUTF8(s); }
static wxString PT(const char* s) { return wxString::FromUTF8(s); }

PelagicRemoteView::PelagicRemoteView(wxWindow* parent, const wxString& brand, std::function<RemoteInfo()> getter,
                                     std::function<std::string(const std::string&)> command, std::function<void()> refresh)
    : wxFrame(parent, wxID_ANY, U("Pelagic \xE2\x80\x94 ") + brand, wxDefaultPosition, wxSize(720, 640),
              wxDEFAULT_FRAME_STYLE | wxFRAME_FLOAT_ON_PARENT),
      m_get(std::move(getter)), m_cmd(std::move(command)), m_refresh(std::move(refresh)), m_timer(this)
{
    SetBackgroundColour(kAbyss);
    auto* v = new wxBoxSizer(wxVERTICAL);

    auto* head = new wxBoxSizer(wxHORIZONTAL);
    auto* ht   = new wxBoxSizer(wxVERTICAL);
    m_title = new wxStaticText(this, wxID_ANY, wxEmptyString);
    m_title->SetFont(ui::font_of(m_title, 8, true));
    m_title->SetForegroundColour(kFoam);
    m_sub = new wxStaticText(this, wxID_ANY, wxEmptyString);
    m_sub->SetForegroundColour(kMist);
    ht->Add(m_title, 0);
    ht->Add(m_sub, 0, wxTOP, 2);
    head->Add(ht, 1, wxALIGN_CENTER_VERTICAL);
    auto* pill = new ui::Pill(this);
    m_pill = pill;
    head->Add(pill, 0, wxALIGN_CENTER_VERTICAL);
    v->Add(head, 0, wxEXPAND | wxALL, 20);

    m_banner = new wxStaticText(this, wxID_ANY, U("   "));
    m_banner->SetForegroundColour(ui::kWarn);
    m_banner->SetBackgroundColour(wxColour(0x3A, 0x2E, 0x12));
    v->Add(m_banner, 0, wxEXPAND | wxLEFT | wxRIGHT, 20);

    // job card
    auto* jc = ui::make_card(this);
    auto* jv = new wxBoxSizer(wxVERTICAL);
    auto* cap = new wxStaticText(jc, wxID_ANY, PT("TRABALHO ATUAL"));
    cap->SetForegroundColour(kMist);
    m_file = new wxStaticText(jc, wxID_ANY, wxEmptyString);
    m_file->SetFont(ui::font_of(m_file, 2, true));
    m_file->SetForegroundColour(kFoam);
    m_pct = new wxStaticText(jc, wxID_ANY, wxEmptyString);
    m_pct->SetFont(ui::font_of(m_pct, 14, true));
    m_pct->SetForegroundColour(kCyan);
    auto* bar = new ui::Bar(jc);
    m_bar = bar;
    m_left = new wxStaticText(jc, wxID_ANY, wxEmptyString);
    m_left->SetForegroundColour(kMist);
    m_idle_art = new ui::Illustration(jc, ui::Illustration::PrinterKind, 110);
    jv->Add(cap, 0, wxALL, 14);
    jv->Add(m_idle_art, 0, wxALIGN_CENTER_HORIZONTAL | wxBOTTOM, 6);
    jv->Add(m_file, 0, wxLEFT | wxRIGHT, 14);
    jv->Add(m_pct, 0, wxLEFT | wxRIGHT | wxTOP, 14);
    jv->Add(bar, 0, wxEXPAND | wxLEFT | wxRIGHT | wxTOP, 14);
    jv->Add(m_left, 0, wxALL, 14);
    auto* ar = new wxBoxSizer(wxHORIZONTAL);
    auto* pause  = new ui::Button(jc, PT("Pausar"));
    auto* resume = new ui::Button(jc, PT("Continuar"));
    auto* cancel = new ui::Button(jc, PT("Cancelar"), ui::Button::Danger);
    auto* light  = new ui::Button(jc, PT("Luz da impressora"), ui::Button::Ghost);
    m_pause = pause; m_resume = resume; m_cancel = cancel; m_light = light;
    for (auto* b : {(wxWindow*) pause, (wxWindow*) resume, (wxWindow*) cancel})
        ar->Add(b, 0, wxRIGHT, 8);
    ar->AddStretchSpacer();
    ar->Add(light, 0);
    jv->Add(ar, 0, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, 14);
    jc->SetSizer(jv);
    v->Add(jc, 0, wxEXPAND | wxALL, 20);

    // temperatures
    auto* tc = ui::make_card(this);
    auto* tv = new wxBoxSizer(wxVERTICAL);
    auto* tcap = new wxStaticText(tc, wxID_ANY, PT("TEMPERATURAS"));
    tcap->SetForegroundColour(kMist);
    m_temps = new wxStaticText(tc, wxID_ANY, wxEmptyString);
    m_temps->SetFont(ui::font_of(m_temps, 3, true));
    m_temps->SetForegroundColour(kFoam);
    tv->Add(tcap, 0, wxALL, 14);
    tv->Add(m_temps, 0, wxLEFT | wxRIGHT | wxBOTTOM, 14);
    tc->SetSizer(tv);
    v->Add(tc, 0, wxEXPAND | wxLEFT | wxRIGHT, 20);

    m_warn = new wxStaticText(this, wxID_ANY, wxEmptyString);
    m_warn->SetForegroundColour(wxColour(0xF5, 0xB9, 0x4A));
    v->Add(m_warn, 0, wxLEFT | wxRIGHT | wxTOP, 20);
    m_note = new wxStaticText(this, wxID_ANY, wxEmptyString);
    m_note->SetForegroundColour(kTide);
    v->Add(m_note, 0, wxALL, 20);
    auto* web = new ui::Button(this, PT("Abrir a nuvem da marca no navegador"), ui::Button::Ghost);
    m_web = web;
    web->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { if (!m_web_url.empty()) wxLaunchDefaultBrowser(wxString::FromUTF8(m_web_url.c_str())); });
    v->Add(web, 0, wxLEFT | wxBOTTOM, 20);
    SetSizer(v);

    auto run = [this](const char* what, bool confirm) {
        if (m_busy) return;
        if (confirm && wxMessageBox(PT("Cancelar a impressão em andamento? Isso não pode ser desfeito."), PT("Cancelar impressão"), wxYES_NO | wxICON_WARNING, this) != wxYES)
            return;
        m_busy = true;
        m_note->SetLabel(PT("Enviando comando…"));
        const std::string w = what;
        wxWeakRef<PelagicRemoteView> self(this);
        std::thread([self, w, this_cmd = m_cmd]() {
            const std::string err = this_cmd(w);
            wxGetApp().CallAfter([self, err]() {
                if (!self) return;
                self->m_busy = false;
                self->m_note->SetLabel(err.empty() ? PT("Comando enviado. O estado é atualizado em alguns segundos.") : wxString::FromUTF8(err));
            });
        }).detach();
    };
    pause->Bind(wxEVT_BUTTON, [run](wxCommandEvent&) { run("pause", false); });
    resume->Bind(wxEVT_BUTTON, [run](wxCommandEvent&) { run("resume", false); });
    cancel->Bind(wxEVT_BUTTON, [run](wxCommandEvent&) { run("cancel", true); });
    light->Bind(wxEVT_BUTTON, [this, run](wxCommandEvent&) { run(m_get().light ? "light_off" : "light_on", false); });

    Bind(wxEVT_TIMER, [this](wxTimerEvent&) { update(); });
    Bind(wxEVT_CLOSE_WINDOW, [this](wxCloseEvent&) { m_timer.Stop(); Destroy(); });
    m_timer.Start(2000);
    if (m_refresh) std::thread(m_refresh).detach();
    update();
    CentreOnParent();
}

void PelagicRemoteView::update()
{
    const RemoteInfo i = m_get();
    m_title->SetLabel(wxString::FromUTF8(i.title.empty() ? "Impressora" : i.title.c_str()));
    {   // the model only when the name the user gave it does not already say it
        wxString sub = wxString::FromUTF8(i.brand.c_str());
        const wxString name = wxString::FromUTF8(i.title.c_str()).Lower(), model = wxString::FromUTF8(i.model.c_str());
        if (!model.empty() && !name.Contains(model.Lower()) && !model.Lower().Contains(name)) sub = model;
        if (i.brand == "Anycubic") sub += U("  \xC2\xB7  experimental");
        sub += U("  \xC2\xB7  ") + (i.live ? wxString(U("ao vivo")) : wxString(U("atualizado ")) + wxDateTime::Now().FormatTime());
        m_sub->SetLabel(sub);
    }
    auto* pill = static_cast<ui::Pill*>(m_pill);
    pill->Set(wxString::FromUTF8(i.state_text.c_str()), !i.online ? ui::kDanger : (i.printing ? ui::kCyan : (i.paused ? ui::kWarn : ui::kOk)));
    const bool offline = !i.found || !i.online;
    m_banner->SetLabel(!i.found ? U("   Impressora n\xC3\xA3o encontrada na conta.") : (offline ? U("   \xF0\x9F\x94\x92  Impressora desligada ou sem internet \xE2\x80\x94 os comandos ficam bloqueados.") : U("   ")));
    m_banner->SetBackgroundColour(offline ? wxColour(0x3A, 0x2E, 0x12) : kAbyss);
    const bool job = i.printing || i.paused;
    m_file->SetLabel(job ? wxString::FromUTF8(i.file.empty() ? "Imprimindo" : i.file.c_str()) : (offline ? PT("Impressora indisponível") : PT("Nenhum trabalho em andamento")));
    m_pct->SetLabel(job && i.progress >= 0 ? wxString::Format("%d%%", i.progress) : wxString(U("\xE2\x80\x94")));
    static_cast<ui::Bar*>(m_bar)->SetValue(job && i.progress > 0 ? i.progress : 0);
    if (job && i.left_seconds > 0)
        m_left->SetLabel(wxString::Format(PT("Faltam %d:%02d h"), i.left_seconds / 3600, (i.left_seconds / 60) % 60));
    else
        m_left->SetLabel(wxEmptyString);
    auto temp = [](const wxString& n, double cur, double tgt) {
        return tgt > 0 ? wxString::Format(PT("%s %.0f °C · alvo %.0f °C"), n, cur, tgt) : wxString::Format(PT("%s %.0f °C · desligado"), n, cur);
    };
    m_temps->SetLabel(i.has_temps ? temp(PT("Bico"), i.nozzle, i.nozzle_target) + wxString("          ") + temp(PT("Mesa"), i.bed, i.bed_target)
                                  : PT("A nuvem desta marca não informa as temperaturas"));
    m_idle_art->Show(!job); // an idle printer gets a picture instead of an empty card
    m_pct->Show(job);
    static_cast<ui::Bar*>(m_bar)->Show(job);
    m_left->Show(job && i.left_seconds > 0);
    static_cast<ui::Button*>(m_pause)->Show(i.printing);
    static_cast<ui::Button*>(m_resume)->Show(i.paused);
    static_cast<ui::Button*>(m_cancel)->Show(job);
    m_web_url = i.web_url;
    static_cast<ui::Button*>(m_web)->Show(!i.web_url.empty());
    static_cast<ui::Button*>(m_pause)->Enable(!offline && i.printing);
    static_cast<ui::Button*>(m_resume)->Enable(!offline && i.paused);
    static_cast<ui::Button*>(m_cancel)->Enable(!offline && job);
    auto* l = static_cast<ui::Button*>(m_light);
    l->Show(i.has_light);
    l->Enable(!offline);
    l->SetLabel(i.light ? PT("Apagar a luz da impressora") : PT("Acender a luz da impressora"));
    if (m_note->GetLabel().empty())
        m_note->SetLabel(PT("A câmera ao vivo desta marca só está no app oficial ou pela rede local."));
    m_warn->SetLabel(i.brand == "Anycubic" ? PT("⚠ Recurso experimental: o estado pode atrasar ou falhar.") : wxString());
    m_warn->Show(i.brand == "Anycubic");
    m_note->Wrap(FromDIP(680));
    Layout();
}

}} // namespace Slic3r::GUI
