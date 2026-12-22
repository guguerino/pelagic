#include "PelagicDeviceHub.hpp"
#include "GUI_App.hpp"
#include "MainFrame.hpp"
#include "PelagicAccount.hpp"
#include "slic3r/Utils/CloudProvider.hpp"
#include "PelagicUi.hpp"
#include "PelagicCatalog.hpp"
#include "PelagicMachineFrame.hpp"
#include "ConfigWizard.hpp"
#include "Tab.hpp"
#include "ConfigWizardTypes.hpp"
#include "DeviceManager.hpp"
#include "DeviceCore/DevManager.h"
#include "slic3r/Utils/NetworkAgentFactory.hpp"
#include "slic3r/Utils/FlashforgeAccount.hpp"
#include "slic3r/Utils/CrealityCloud.hpp"
#include "slic3r/Utils/AnycubicCloud.hpp"
#include "PelagicRemote.hpp"
#include "PelagicNotify.hpp"
#include <wx/checkbox.h>
#include <wx/datetime.h>
#include "slic3r/Utils/FlashforgePrinterAgent.hpp"
#include "slic3r/Utils/NetworkAgent.hpp"
#include "libslic3r/PresetBundle.hpp"

#include <set>
#include <wx/button.h>
#include <wx/listbox.h>
#include <wx/msgdlg.h>
#include <wx/textdlg.h>
#include <wx/dialog.h>
#include <wx/textctrl.h>
#include <wx/choice.h>
#include <wx/simplebook.h>
#include <wx/scrolwin.h>
#include <wx/wrapsizer.h>
#include <boost/algorithm/string.hpp>
#include <wx/sizer.h>
#include <wx/stattext.h>

namespace Slic3r { namespace GUI {

namespace ui = pelagic_ui;

namespace {
const wxColour kAbyss(0x04, 0x14, 0x1D), kDeep(0x0B, 0x3B, 0x4D), kCyan(0x5B, 0xE6, 0xD6), kFoam(0xF2, 0xFF, 0xFD), kMist(0x9F, 0xD9, 0xD3);
wxString PT(const char* u) { return wxString::FromUTF8(u); }

wxStaticText* text(wxWindow* p, const wxString& s, const wxColour& c, int grow = 0, bool bold = false, int wrap = 0)
{
    auto* t = new wxStaticText(p, wxID_ANY, s);
    auto  f = t->GetFont();
    f.SetPointSize(f.GetPointSize() + grow);
    if (bold)
        f.SetWeight(wxFONTWEIGHT_BOLD);
    t->SetFont(f);
    t->SetForegroundColour(c);
    if (wrap)
        t->Wrap(wrap);
    return t;
}
} // namespace

bool PelagicDeviceHub::current_is_flashforge()
{
    auto* pb = wxGetApp().preset_bundle;
    return pb && pb->printers.get_edited_preset().config.opt_string("printer_agent") == FLASHFORGE_PRINTER_AGENT_ID;
}

wxWindow* PelagicDeviceHub::card(wxWindow* parent, const wxString& title, const wxString& sub, wxStaticText** sub_out, ui::Button** btn_out,
                                 const wxString& button_label)
{
    auto* p = ui::make_card(parent);
    auto* h = new wxBoxSizer(wxHORIZONTAL);
    auto* v = new wxBoxSizer(wxVERTICAL);
    v->Add(text(p, title, kFoam, 3, true), 0, wxBOTTOM, 4);
    auto* s = text(p, sub, kMist, 0, false, 360);
    v->Add(s, 0);
    if (sub_out)
        *sub_out = s;
    h->Add(v, 1, wxALL | wxALIGN_CENTER_VERTICAL, 14);
    auto* b = new ui::Button(p, button_label, button_label == PT("Abrir controle") ? ui::Button::Primary : ui::Button::Secondary);
    h->Add(b, 0, wxALL | wxALIGN_CENTER_VERTICAL, 14);
    if (btn_out)
        *btn_out = b;
    p->SetSizer(h);
    return p;
}

namespace {
using pelagic_ui::Badge;

Badge status_badge(bool cloud, const std::string& status)
{
    const std::string s = boost::to_lower_copy(status);
    if (s.find("print") != std::string::npos || s.find("busy") != std::string::npos)
        return {PT("Imprimindo"), kCyan};
    if (s.find("offline") != std::string::npos || s == "off")
        return {PT("Offline"), wxColour(0xFF, 0x6B, 0x6B)};
    if (s.find("error") != std::string::npos || s.find("fault") != std::string::npos)
        return {PT("Erro"), wxColour(0xFF, 0x6B, 0x6B)};
    if (s.find("pause") != std::string::npos)
        return {PT("Pausada"), wxColour(0xF5, 0xB9, 0x4A)};
    if (s.find("ready") != std::string::npos || s.find("idle") != std::string::npos || s.find("online") != std::string::npos || s.find("standby") != std::string::npos)
        return {PT("Pronta"), wxColour(0x6B, 0xE5, 0x9B)};
    return cloud ? Badge{PT("Na conta"), wxColour(0x0F, 0x9B, 0xB0)} : Badge{PT("Na rede"), wxColour(0x0F, 0x9B, 0xB0)};
}

// The picture that represents a brand: a well known recent model, not simply the newest one.
const pelagic_ui::ModelInfo& hero_of(const pelagic_ui::BrandInfo& b)
{
    const char* want = b.vendor == "Flashforge" ? "Flashforge Adventurer 5M Pro" : b.vendor == "BBL" ? "Bambu Lab H2D" :
                       b.vendor == "Creality" ? "Creality K2 Plus" : b.vendor == "Anycubic" ? "Anycubic Kobra S1" : "";
    for (auto& m : b.models)
        if (m.name == want && !m.cover.empty()) return m;
    for (auto& m : b.models)
        if (!m.cover.empty()) return m;
    return b.models.front();
}

wxString machine_title(const std::string& name, const pelagic_ui::ModelInfo* mi)
{
    wxString n = wxString::FromUTF8(name.c_str());
    if (mi && !n.Lower().Contains(wxString::FromUTF8(mi->brand.c_str()).Lower()))
        return wxString::FromUTF8(mi->brand.c_str()) + " " + n;
    return n;
}

std::vector<pelagic_ui::ConnRow> conn_rows(const pelagic_ui::ModelInfo& m, const std::string& vendor)
{
    std::vector<pelagic_ui::ConnRow> r;
    if (m.cloud)
        r.push_back({PT("Nuvem do fabricante"), vendor == "BBL" ? PT("Via plugin Bambu · exige conta") : vendor == "Anycubic" ? PT("Experimental · exige conta") : PT("Disponível · exige conta"), vendor == "BBL" || vendor == "Anycubic" ? 1 : 2});
    else
        r.push_back({PT("Nuvem do fabricante"), PT("Ainda não disponível"), 0});
    r.push_back({PT("Rede local"), PT("Disponível"), 2});
    if (vendor == "Creality" || vendor == "Anycubic")
        r.push_back({PT("Câmera"), m.camera ? PT("Só pela rede local") : PT("Depende do kit"), 1});
    else
        r.push_back({PT("Câmera"), m.camera ? PT("Disponível") : PT("Depende do kit"), m.camera ? 2 : 1});
    return r;
}

wxStaticText* section_label(wxWindow* p, const wxString& s)
{
    auto* t = text(p, s, wxColour(0x84, 0xB4, 0xBA), 0, true);
    return t;
}
} // namespace

namespace { PelagicDeviceHub* s_hub = nullptr; }

void PelagicDeviceHub::tour(const std::string& what)
{
    if (!s_hub) return;
    if (what == "list") {
        s_hub->m_forced_list = true;
        s_hub->m_brand_open.clear();
        if (std::getenv("PELAGIC_TOUR_ACCOUNTS") && s_hub->m_list_scroll && s_hub->m_acct_ff_lbl) { // capture the CONTAS section
            s_hub->m_list_scroll->Layout();
            s_hub->m_list_scroll->FitInside();
            int ppu = 0, ppy = 0, vx = 0, vy = 0;
            s_hub->m_list_scroll->GetScrollPixelsPerUnit(&ppu, &ppy);
            s_hub->m_list_scroll->GetViewStart(&vx, &vy);
            const int y = s_hub->m_acct_ff_lbl->GetParent()->GetScreenPosition().y - s_hub->m_list_scroll->GetScreenPosition().y + vy * std::max(1, ppy);
            s_hub->m_list_scroll->Scroll(0, std::max(0, (y - 20) / std::max(1, ppy)));
        }
    } else if (what.rfind("remote:", 0) == 0) { // open the remote view of a demo machine
        for (size_t i = 0; i < s_hub->m_entries.size(); ++i)
            if (s_hub->m_entries[i].id == what.substr(7)) { s_hub->connect_entry((int) i); break; }
    } else if (what.rfind("brand:", 0) == 0) {
        s_hub->m_forced_list = true;
        s_hub->open_brand(what.substr(6));
    } else if (what.rfind("details:", 0) == 0) {
        const size_t c = what.find(':', 8);
        if (c == std::string::npos) return;
        if (const ui::BrandInfo* b = ui::find_brand(what.substr(8, c - 8)))
            for (auto& m : b->models)
                if (m.name == what.substr(c + 1)) {
                    s_hub->show_model_details(m);
                    break;
                }
    }
}

PelagicDeviceHub::PelagicDeviceHub(wxWindow* parent, wxWindow* monitor) : wxPanel(parent), m_monitor(monitor), m_timer(this)
{
    s_hub = this;
    SetBackgroundColour(kAbyss);
    auto* v = new wxBoxSizer(wxVERTICAL);
    m_book = new wxSimplebook(this);
    m_book->SetBackgroundColour(kAbyss);
    m_book->AddPage(build_list_page(m_book), wxEmptyString);
    m_book->AddPage(build_flashforge_page(m_book), wxEmptyString);
    m_book->AddPage(build_brand_page(m_book), wxEmptyString);
    v->Add(m_book, 1, wxEXPAND);
    SetSizer(v);
    Bind(wxEVT_TIMER, [this](wxTimerEvent&) { refresh(); });
}

wxPanel* PelagicDeviceHub::build_list_page(wxWindow* parent)
{
    auto* page = new wxPanel(parent);
    page->SetBackgroundColour(kAbyss);
    auto* pv = new wxBoxSizer(wxVERTICAL);
    m_list_scroll = new wxScrolledWindow(page, wxID_ANY, wxDefaultPosition, wxDefaultSize, wxVSCROLL);
    m_list_scroll->SetBackgroundColour(kAbyss);
    m_list_scroll->SetScrollRate(0, 16);
    auto* p   = m_list_scroll;
    auto* col = new wxBoxSizer(wxVERTICAL);

    // header
    auto* head = new wxBoxSizer(wxHORIZONTAL);
    auto* ht   = new wxBoxSizer(wxVERTICAL);
    ht->Add(text(p, PT("Selecione sua máquina"), kCyan, 8, true), 0, wxBOTTOM, 4);
    ht->Add(text(p, PT("Abra o controle de uma impressora conectada ou escolha a marca para adicionar uma nova."), kMist), 0);
    head->Add(ht, 1, wxALIGN_CENTER_VERTICAL);
    m_ff_login = new ui::Button(p, PT("Entrar na conta Flashforge…"), ui::Button::Ghost);
    head->Add(m_ff_login, 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 8);
    auto* add = new ui::Button(p, PT("Adicionar impressora…"), ui::Button::Primary);
    head->Add(add, 0, wxALIGN_CENTER_VERTICAL);
    col->Add(head, 0, wxEXPAND | wxBOTTOM, 22);

    // your machines
    m_machine_title = section_label(p, PT("SUAS MÁQUINAS"));
    col->Add(m_machine_title, 0, wxBOTTOM, 10);
    m_machine_grid = new ui::Flow(p);
    col->Add(m_machine_grid, 0, wxEXPAND | wxBOTTOM, 6);
    m_machine_empty = ui::make_card(p);
    {
        auto* eh = new wxBoxSizer(wxHORIZONTAL);
        auto* il = new ui::Illustration(m_machine_empty, ui::Illustration::PrinterKind, 112);
        eh->Add(il, 0, wxALL | wxALIGN_CENTER_VERTICAL, 18);
        auto* et = new wxBoxSizer(wxVERTICAL);
        et->Add(text(m_machine_empty, PT("Nenhuma máquina por aqui ainda"), kFoam, 3, true), 0, wxBOTTOM, 4);
        m_ff_sub = text(m_machine_empty, PT("Entre na conta Flashforge para ver suas impressoras de qualquer lugar, ou ligue uma na rede local — elas aparecem sozinhas."), kMist, 0, false, 420);
        et->Add(m_ff_sub, 0, wxBOTTOM, 10);
        auto* eb  = new wxBoxSizer(wxHORIZONTAL);
        auto* srch = new ui::Button(m_machine_empty, PT("Procurar na rede"));
        eb->Add(srch, 0, wxRIGHT, 8);
        et->Add(eb, 0);
        eh->Add(et, 1, wxALIGN_CENTER_VERTICAL | wxRIGHT, 18);
        m_machine_empty->SetSizer(eh);
        srch->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { search(); });
    }
    col->Add(m_machine_empty, 0, wxEXPAND | wxBOTTOM, 6);
    m_ff_hint = text(p, wxEmptyString, kMist, 0, false, 700);
    col->Add(m_ff_hint, 0, wxBOTTOM, 14);

    // accounts: one row per brand that has a cloud account, plus the honest LAN-only ones
    col->Add(section_label(p, PT("CONTAS")), 0, wxBOTTOM, 10);
    {
        auto* card = ui::make_card(p);
        auto* cv   = new wxBoxSizer(wxVERTICAL);
        auto  row  = [&](const wxString& brand, const wxString& sub, wxStaticText** lbl, ui::Button** btn) {
            auto* r  = new wxBoxSizer(wxHORIZONTAL);
            auto* tv = new wxBoxSizer(wxVERTICAL);
            tv->Add(text(card, brand, kFoam, 1, true), 0);
            auto* st = text(card, sub, kMist);
            if (lbl) *lbl = st;
            tv->Add(st, 0);
            r->Add(tv, 1, wxALIGN_CENTER_VERTICAL);
            if (btn) {
                *btn = new ui::Button(card, PT("Entrar…"), ui::Button::Primary);
                r->Add(*btn, 0, wxALIGN_CENTER_VERTICAL);
            }
            cv->Add(r, 0, wxEXPAND | wxALL, 12);
        };
        row(wxString::FromUTF8("Flashforge"), PT("Sem conta"), &m_acct_ff_lbl, &m_acct_ff_btn);
        row(wxString::FromUTF8("Bambu Lab"), PT("Sem conta"), &m_acct_bbl_lbl, &m_acct_bbl_btn);
        row(wxString::FromUTF8("Creality"), PT("Sem conta"), &m_acct_cr_lbl, &m_acct_cr_btn);
        row(wxString::FromUTF8("Anycubic"), PT("Sem conta"), &m_acct_ac_lbl, &m_acct_ac_btn);
        // one switch for every brand: a desktop notice when a print ends, fails, or the printer drops offline
        auto* notify = new wxCheckBox(card, wxID_ANY, PT("Avisar na tela quando uma impressão terminar, falhar ou a impressora ficar offline"));
        notify->SetForegroundColour(kMist);
        notify->SetValue(PelagicNotify::enabled());
        notify->Bind(wxEVT_CHECKBOX, [notify](wxCommandEvent&) { PelagicNotify::set_enabled(notify->GetValue()); });
        cv->Add(notify, 0, wxLEFT | wxRIGHT | wxBOTTOM, 14);
        card->SetSizer(cv);
        col->Add(card, 0, wxEXPAND | wxBOTTOM, 20);
        m_acct_ff_btn->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) {
            auto& a = FlashforgeAccount::get();
            if (a.logged_in()) {
                if (wxMessageBox(PT("Sair da conta Flashforge neste computador?"), PT("Conta Flashforge"), wxYES_NO | wxICON_QUESTION, this) == wxYES)
                    std::thread([] { FlashforgeAccount::get().logout(); }).detach();
            } else {
                PelagicAccount::show_web_login(this);
            }
            refresh();
        });
        m_acct_cr_btn->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) {
            auto& cc = CrealityCloud::get();
            if (cc.logged_in()) {
                if (wxMessageBox(PT("Sair da conta Creality neste computador?"), PT("Conta Creality"), wxYES_NO | wxICON_QUESTION, this) == wxYES) {
                    cc.logout();
                    refresh();
                }
                return;
            }
            PelagicAccount::show_creality_login(this);
            refresh();
        });
        m_acct_ac_btn->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) {
            auto& ac = AnycubicCloud::get();
            if (ac.logged_in()) {
                if (wxMessageBox(PT("Sair da conta Anycubic neste computador?"), PT("Conta Anycubic"), wxYES_NO | wxICON_QUESTION, this) == wxYES) {
                    ac.logout();
                    refresh();
                }
                return;
            }
            PelagicAccount::show_anycubic_login(this);
            refresh();
        });
        m_acct_bbl_btn->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) {
            if (!NetworkAgent::is_network_module_loaded() || !wxGetApp().getAgent()) {
                // The Bambu cloud (login, printers, camera) runs through Bambu's own network plugin: offer to install it.
                wxGetApp().show_network_plugin_download_dialog(false);
                refresh();
                return;
            }
            if (wxGetApp().is_user_login(BBL_CLOUD_PROVIDER)) {
                if (wxMessageBox(PT("Sair da conta Bambu Lab neste computador?"), PT("Conta Bambu Lab"), wxYES_NO | wxICON_QUESTION, this) == wxYES)
                    wxGetApp().request_user_logout(BBL_CLOUD_PROVIDER, true);
            } else {
                wxGetApp().request_login(true, BBL_CLOUD_PROVIDER);
            }
        });
    }

    // print history: every print the app watched end (any brand), newest first
    col->Add(section_label(p, PT("HISTÓRICO DE IMPRESSÕES")), 0, wxBOTTOM, 10);
    {
        m_hist_card = ui::make_card(p);
        auto* cv    = new wxBoxSizer(wxVERTICAL);
        m_hist_rows = new wxBoxSizer(wxVERTICAL);
        cv->Add(m_hist_rows, 0, wxEXPAND | wxALL, 6);
        m_hist_card->SetSizer(cv);
        col->Add(m_hist_card, 0, wxEXPAND | wxBOTTOM, 20);
        rebuild_history();
    }

    // brands
    col->Add(section_label(p, PT("MARCAS COMPATÍVEIS")), 0, wxBOTTOM, 4);
    col->Add(text(p, PT("Escolha a marca para ver os modelos de cada uma, do mais recente ao mais antigo."), kMist), 0, wxBOTTOM, 10);
    m_brand_grid = new ui::Flow(p);
    col->Add(m_brand_grid, 0, wxEXPAND | wxBOTTOM, 14);
    col->Add(section_label(p, PT("OUTRAS MARCAS")), 0, wxBOTTOM, 10);
    m_other_grid = new ui::Flow(p);
    col->Add(m_other_grid, 0, wxEXPAND);

    auto* margin = new wxBoxSizer(wxHORIZONTAL);
    margin->Add(col, 1, wxEXPAND | wxLEFT | wxRIGHT | wxTOP | wxBOTTOM, 32);
    p->SetSizer(margin);
    p->Bind(wxEVT_SIZE, [p](wxSizeEvent& e) {
        e.Skip();
        p->CallAfter([p] { p->Layout(); p->FitInside(); });
    });
    pv->Add(p, 1, wxEXPAND);
    page->SetSizer(pv);

    m_ff_login->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { PelagicAccount::show_web_login(this); refresh(); });
    add->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { add_printer(); });
    rebuild_brands();
    return page;
}

void PelagicDeviceHub::rebuild_history()
{
    if (!m_hist_rows) return;
    m_hist_ver = PelagicNotify::history_version();
    m_hist_rows->Clear(true);
    const auto items = PelagicNotify::history();
    if (items.empty()) {
        auto* t = text(m_hist_card, PT("Ainda nada por aqui. As impressões que o Pelagic vir terminar, falhar ou parar, em qualquer marca, aparecem nesta lista."), kMist, 0, false, 700);
        m_hist_rows->Add(t, 0, wxALL, 10);
    } else {
        size_t shown = 0;
        for (const auto& it : items) {
            if (++shown > 8) break;
            wxString when = wxDateTime((time_t) it.when).Format(wxString::FromUTF8("%d/%m %H:%M"));
            wxColour col  = it.result == "ok" ? wxColour(0x6B, 0xE5, 0x9B) : it.result == "failed" ? wxColour(0xFF, 0x6B, 0x6B)
                          : it.result == "idle" ? wxColour(0x84, 0xB4, 0xBA) : wxColour(0xF5, 0xB9, 0x4A);
            wxString what = it.result == "ok" ? PT("Concluída") : it.result == "failed" ? PT("Falhou") : it.result == "stopped" ? PT("Interrompida")
                          : it.result == "offline" ? PT("Ficou offline") : PT("Terminou");
            auto* r  = new wxBoxSizer(wxHORIZONTAL);
            auto* dt = text(m_hist_card, when, kMist);
            dt->SetMinSize(wxSize(FromDIP(90), -1));
            auto* tv = new wxBoxSizer(wxVERTICAL);
            tv->Add(text(m_hist_card, it.file.empty() ? PT("(arquivo não informado)") : wxString::FromUTF8(it.file), kFoam, 0, true), 0);
            tv->Add(text(m_hist_card, wxString::FromUTF8(it.printer) + PT("  ·  ") + wxString::FromUTF8(it.brand), kMist), 0);
            auto* st = text(m_hist_card, what, col, 0, true);
            r->Add(dt, 0, wxALIGN_CENTER_VERTICAL | wxLEFT, 8);
            r->Add(tv, 1, wxALIGN_CENTER_VERTICAL | wxLEFT, 10);
            r->Add(st, 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 12);
            m_hist_rows->Add(r, 0, wxEXPAND | wxTOP | wxBOTTOM, 6);
        }
        if (!std::getenv("PELAGIC_DEMO")) {
            auto* clr = new ui::Button(m_hist_card, PT("Limpar histórico"), ui::Button::Ghost);
            clr->Bind(wxEVT_BUTTON, [](wxCommandEvent&) { PelagicNotify::clear_history(); });
            m_hist_rows->Add(clr, 0, wxALL, 6);
        }
    }
    m_hist_card->Layout();
    if (m_list_scroll) { m_list_scroll->Layout(); m_list_scroll->FitInside(); }
}

void PelagicDeviceHub::rebuild_brands()
{
    if (!m_brand_grid) return;
    m_brand_grid->Clear();
    m_other_grid->Clear();
    auto& acc = FlashforgeAccount::get();
    for (auto& b : ui::catalog()) {
        ui::Flow* grid = b.featured ? m_brand_grid : m_other_grid;
        auto*        t    = new ui::Tile(grid, wxSize(236, 250));
        const ui::ModelInfo& newest = b.models.front();
        std::vector<ui::Badge> badges;
        if (b.cloud) badges.push_back({PT("Nuvem"), kCyan});
        if (b.lan) badges.push_back({PT("Rede local"), wxColour(0x0F, 0x9B, 0xB0)});
        if (newest.camera) badges.push_back({b.vendor == "Flashforge" || b.vendor == "BBL" ? PT("Câmera") : PT("Câmera local"), kMist});
        ui::Badge status;
        if (b.vendor == "Flashforge")
            status = acc.logged_in() ? ui::Badge{PT("Conta conectada"), wxColour(0x6B, 0xE5, 0x9B)} : ui::Badge{PT("Sem conta"), wxColour(0x84, 0xB4, 0xBA)};
        else if (b.vendor == "BBL")
            status = !NetworkAgent::is_network_module_loaded() ? ui::Badge{PT("Falta o plugin"), wxColour(0xF5, 0xB9, 0x4A)}
                   : wxGetApp().is_user_login() ? ui::Badge{PT("Conta conectada"), wxColour(0x6B, 0xE5, 0x9B)} : ui::Badge{PT("Sem conta"), wxColour(0x84, 0xB4, 0xBA)};
        else if (b.vendor == "Creality")
            status = CrealityCloud::get().logged_in() ? ui::Badge{PT("Conta conectada"), wxColour(0x6B, 0xE5, 0x9B)} : ui::Badge{PT("Sem conta"), wxColour(0x84, 0xB4, 0xBA)};
        else if (b.vendor == "Anycubic")
            status = ui::Badge{PT("Experimental"), wxColour(0xF5, 0xB9, 0x4A)};
        else
            status = ui::Badge{PT("Só rede local"), wxColour(0x84, 0xB4, 0xBA)};
        t->set(wxString::FromUTF8(b.name),
               newest.release ? wxString::Format(b.models.size() == 1 ? PT("%d modelo · lançado em %d") : PT("%d modelos · mais recente %d"), (int) b.models.size(), newest.release / 100)
                              : wxString::Format(b.models.size() == 1 ? PT("%d modelo") : PT("%d modelos"), (int) b.models.size()),
               ui::load_cover(hero_of(b).cover, 520), badges, status);
        const std::string vendor = b.vendor;
        t->Bind(wxEVT_BUTTON, [this, vendor](wxCommandEvent&) { open_brand(vendor); });
        t->Bind(wxEVT_MENU, [this, vendor](wxCommandEvent&) { show_brand_details(vendor); });
        
    }
    m_brand_grid->Relayout();
    m_other_grid->Relayout();
    if (m_list_scroll) { m_list_scroll->Layout(); m_list_scroll->FitInside(); }
}

wxPanel* PelagicDeviceHub::build_brand_page(wxWindow* parent)
{
    auto* page = new wxPanel(parent);
    page->SetBackgroundColour(kAbyss);
    auto* v = new wxBoxSizer(wxVERTICAL);
    auto* bar = new wxPanel(page);
    bar->SetBackgroundColour(pelagic_ui::kCard);
    auto* bs = new wxBoxSizer(wxHORIZONTAL);
    auto* back = new ui::Button(bar, PT("← Máquinas"), ui::Button::Ghost);
    bs->Add(back, 0, wxALL | wxALIGN_CENTER_VERTICAL, 8);
    m_brand_title = text(bar, wxEmptyString, kFoam, 3, true);
    bs->Add(m_brand_title, 0, wxALIGN_CENTER_VERTICAL | wxLEFT, 6);
    bs->AddStretchSpacer();
    m_model_search = new wxTextCtrl(bar, wxID_ANY, wxEmptyString, wxDefaultPosition, wxSize(220, -1));
    m_model_search->SetHint(PT("Buscar modelo…"));
    m_model_search->SetBackgroundColour(pelagic_ui::kCard);
    m_model_search->SetForegroundColour(kFoam);
    m_model_search->Bind(wxEVT_TEXT, [this](wxCommandEvent& e) {
        e.Skip();
        if (m_model_filter == m_model_search->GetValue()) return;
        m_model_filter = m_model_search->GetValue();
        const std::string cur = m_brand_open;
        if (!cur.empty()) CallAfter([this, cur] { open_brand(cur); });
    });
    bs->Add(m_model_search, 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 14);
    m_brand_sub = text(bar, wxEmptyString, kMist);
    bs->Add(m_brand_sub, 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 14);
    bar->SetSizer(bs);
    v->Add(bar, 0, wxEXPAND);
    m_brand_scroll = new wxScrolledWindow(page, wxID_ANY, wxDefaultPosition, wxDefaultSize, wxVSCROLL);
    m_brand_scroll->SetBackgroundColour(kAbyss);
    m_brand_scroll->SetScrollRate(0, 16);
    m_model_grid = new ui::Flow(m_brand_scroll);
    auto* margin = new wxBoxSizer(wxVERTICAL);
    margin->Add(m_model_grid, 0, wxEXPAND | wxALL, 28);
    m_brand_scroll->SetSizer(margin);
    m_brand_scroll->Bind(wxEVT_SIZE, [this](wxSizeEvent& e) {
        e.Skip();
        m_brand_scroll->CallAfter([this] { m_brand_scroll->Layout(); m_brand_scroll->FitInside(); });
    });
    v->Add(m_brand_scroll, 1, wxEXPAND);
    page->SetSizer(v);
    back->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { m_brand_open.clear(); show_page(Page::List); });
    return page;
}

void PelagicDeviceHub::open_brand(const std::string& vendor)
{
    const ui::BrandInfo* b = ui::find_brand(vendor);
    if (!b) return;
    if (m_brand_open != vendor) { m_model_filter.clear(); if (m_model_search) m_model_search->ChangeValue(wxEmptyString); }
    m_brand_open = vendor;
    if (m_model_search) m_model_search->Show(b->models.size() > 12);
    m_model_grid->Clear();
    m_brand_title->SetLabel(wxString::FromUTF8(b->name));
    m_brand_sub->SetLabel(wxString::Format(b->models.size() == 1 ? PT("%d modelo · %s") : PT("%d modelos · do mais recente ao mais antigo · %s"), (int) b->models.size(), b->cloud ? PT("nuvem + rede local") : PT("controle pela rede local")));
    bool uni_cam = true, uni_cloud = true;
    for (auto& m : b->models) { uni_cam = uni_cam && m.camera == b->models.front().camera; uni_cloud = uni_cloud && m.cloud == b->models.front().cloud; }
    int last_year = -1;
    int recent_cut = 0; // "Novo" = released in the last 6 months
    { const wxDateTime now = wxDateTime::Now(); int y = now.GetYear(), mo = (int) now.GetMonth() + 1 - 6; if (mo < 1) { mo += 12; --y; } recent_cut = y * 100 + mo; }
    const wxString flt = m_model_filter.Lower();
    int shown = 0;
    for (auto& m : b->models) {
        if (!flt.empty() && !wxString::FromUTF8(m.name).Lower().Contains(flt)) continue;
        ++shown;
        const int year = m.release / 100;
        if (year != last_year) {
            last_year = year;
            auto* h = new wxStaticText(m_model_grid, wxID_ANY, year ? wxString::Format("%d", year) : PT("Sem data de lançamento"));
            h->SetName("flow-break");
            h->SetFont(ui::font_of(h, 4, true));
            h->SetForegroundColour(kCyan);
            h->SetBackgroundColour(kAbyss);
            h->SetMinSize(wxSize(-1, h->GetBestSize().y + 6));
        }
        auto* t = new ui::Tile(m_model_grid, wxSize(236, 196));
        std::vector<ui::Badge> badges;
        // what is the same for the whole brand is said once in the header, only what differs is shown per model
        if (m.cloud) badges.push_back({PT("Nuvem"), kCyan});
        if (m.lan) badges.push_back({PT("Rede local"), wxColour(0x0F, 0x9B, 0xB0)});
        if (m.release >= recent_cut) badges.push_back({PT("Novo"), wxColour(0x6B, 0xE5, 0x9B)});
        ui::Badge st; // the year is the group heading; the month stays in the subtitle
        t->set(wxString::FromUTF8(m.short_name), PT("Lançamento ") + ui::release_text(m), ui::load_cover(m.cover, 520), badges, st);
        const std::string name = m.name;
        auto handler = [this, vendor, name](wxCommandEvent&) {
            if (const ui::BrandInfo* bb = ui::find_brand(vendor))
                for (auto& mm : bb->models)
                    if (mm.name == name) { show_model_details(mm); break; }
        };
        t->Bind(wxEVT_BUTTON, handler);
        t->Bind(wxEVT_MENU, handler);
        
    }
    if (!flt.empty() && shown == 0) {
        auto* h = new wxStaticText(m_model_grid, wxID_ANY, PT("Nenhum modelo encontrado para essa busca."));
        h->SetName("flow-break");
        h->SetForegroundColour(kMist);
        h->SetBackgroundColour(kAbyss);
    }
    m_model_grid->Relayout();
    m_brand_scroll->Scroll(0, 0);
    m_brand_scroll->Layout();
    m_brand_scroll->FitInside();
    show_page(Page::List);
}

void PelagicDeviceHub::show_brand_details(const std::string& vendor)
{
    const ui::BrandInfo* b = ui::find_brand(vendor);
    if (!b) return;
    std::vector<ui::Badge> badges;
    if (b->cloud) badges.push_back({PT("Nuvem"), kCyan});
    if (b->lan) badges.push_back({PT("Rede local"), wxColour(0x0F, 0x9B, 0xB0)});
    std::vector<ui::DetailRow> rows;
    rows.push_back({PT("Modelos"), wxString::Format("%d", (int) b->models.size())});
    rows.push_back({PT("Mais recente"), wxString::FromUTF8(b->models.front().short_name) + " (" + ui::release_text(b->models.front()) + ")"});
    std::vector<ui::ConnRow> conns = conn_rows(b->models.front(), b->vendor);
    const int r = ui::show_details(this, wxString::FromUTF8(b->name), PT("Marca compatível"), ui::load_cover(hero_of(*b).cover, 520), badges, rows, conns,
                                   wxString(), PT("Ver modelos"));
    if (r == wxID_OK)
        open_brand(vendor);
}

void PelagicDeviceHub::show_model_details(const ui::ModelInfo& mref)
{
    ui::ModelInfo m = mref;
    ui::load_details(m);
    std::vector<ui::Badge> badges;
    if (m.cloud) badges.push_back({PT("Nuvem"), kCyan});
    if (m.lan) badges.push_back({PT("Rede local"), wxColour(0x0F, 0x9B, 0xB0)});
    if (m.camera) badges.push_back({m.vendor == "Creality" || m.vendor == "Anycubic" ? PT("Câmera local") : PT("Câmera"), kMist});
    std::vector<ui::DetailRow> rows;
    rows.push_back({PT("Lançamento"), ui::release_text(m)});
    rows.push_back({PT("Área de impressão"), m.bed_x > 0 ? wxString::Format("%.0f × %.0f × %.0f mm", m.bed_x, m.bed_y, m.bed_z) : PT("—")});
    rows.push_back({PT("Bicos"), m.nozzles.empty() ? PT("—") : wxString::FromUTF8(m.nozzles)});
    rows.push_back({PT("Câmera"), m.camera ? (m.vendor == "Creality" || m.vendor == "Anycubic" ? PT("Rede local") : PT("Compatível")) : PT("Depende do kit")});
    const int r = ui::show_details(this, wxString::FromUTF8(m.short_name), wxString::FromUTF8(m.brand), ui::load_cover(m.cover, 520), badges, rows,
                                   conn_rows(m, m.vendor), wxString(), PT("Usar esta impressora"));
    if (r == wxID_OK)
        use_model(m);
}

bool PelagicDeviceHub::use_model(const ui::ModelInfo& m)
{
    auto* pb = wxGetApp().preset_bundle;
    if (!pb) return false;
    std::string best;
    for (const Preset& p : pb->printers) {
        if (!p.is_visible || p.config.opt_string("printer_model") != m.name)
            continue;
        if (best.empty() || (p.name.find("0.4") != std::string::npos && best.find("0.4") == std::string::npos))
            best = p.name;
    }
    if (best.empty()) {
        // not installed yet: the wizard lets the user pick the model and its nozzles
        wxMessageBox(PT("Este modelo ainda não está instalado. Vou abrir o assistente: marque o modelo e os bicos que você usa."),
                     wxString::FromUTF8(m.name), wxOK | wxICON_INFORMATION, this);
        add_printer();
        return false;
    }
    m_brand_open.clear();
    m_forced_list = false;
    if (m.vendor != "Flashforge")
        m_pending_stock = true;
    if (Tab* t = wxGetApp().get_tab(Preset::TYPE_PRINTER))
        t->select_preset(best);
    return true;
}

wxPanel* PelagicDeviceHub::build_flashforge_page(wxWindow* parent)
{
    auto* p = new wxPanel(parent);
    p->SetBackgroundColour(kAbyss);
    auto* v = new wxBoxSizer(wxVERTICAL);

    auto* bar = new wxPanel(p);
    bar->SetBackgroundColour(kDeep);
    auto* bs = new wxBoxSizer(wxHORIZONTAL);
    auto* back = new ui::Button(bar, PT("← Máquinas"), ui::Button::Ghost);
    bs->Add(back, 0, wxALL | wxALIGN_CENTER_VERTICAL, 8);
    bs->Add(text(bar, PT("Flashforge"), kFoam, 3, true), 0, wxALIGN_CENTER_VERTICAL | wxLEFT, 6);
    bs->AddStretchSpacer();
    m_account_lbl = text(bar, wxEmptyString, kMist);
    bs->Add(m_account_lbl, 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 8);
    m_login2 = new ui::Button(bar, PT("Entrar na conta…"), ui::Button::Ghost);
    bs->Add(m_login2, 0, wxALL | wxALIGN_CENTER_VERTICAL, 8);
    bar->SetSizer(bs);
    v->Add(bar, 0, wxEXPAND);

    m_ff_book = new wxSimplebook(p);
    m_ff_book->SetBackgroundColour(kAbyss);

    // connect page: the machines as cards, one click to connect
    auto* cp = new wxPanel(m_ff_book);
    cp->SetBackgroundColour(kAbyss);
    auto* co  = new wxBoxSizer(wxVERTICAL);
    auto* col = new wxBoxSizer(wxVERTICAL);
    col->Add(text(cp, PT("Escolha a impressora para controlar"), kCyan, 6, true), 0, wxBOTTOM, 4);
    m_found_hint = text(cp, wxEmptyString, kMist, 0, false, 700);
    col->Add(m_found_hint, 0, wxBOTTOM, 14);
    m_conn_grid = new ui::Flow(cp);
    col->Add(m_conn_grid, 0, wxEXPAND | wxBOTTOM, 6);
    m_conn_panel = ui::make_card(cp);
    {
        auto* eh = new wxBoxSizer(wxHORIZONTAL);
        eh->Add(new ui::Illustration(m_conn_panel, ui::Illustration::SearchKind, 104), 0, wxALL | wxALIGN_CENTER_VERTICAL, 16);
        auto* et = new wxBoxSizer(wxVERTICAL);
        et->Add(text(m_conn_panel, PT("Procurando impressoras…"), kFoam, 3, true), 0, wxBOTTOM, 4);
        et->Add(text(m_conn_panel, PT("As da rede local aparecem sozinhas. Para ver as da conta, entre na conta Flashforge."), kMist, 0, false, 420), 0);
        eh->Add(et, 1, wxALIGN_CENTER_VERTICAL | wxRIGHT, 16);
        m_conn_panel->SetSizer(eh);
    }
    col->Add(m_conn_panel, 0, wxEXPAND | wxBOTTOM, 14);
    auto* again = new ui::Button(cp, PT("Procurar de novo"));
    col->Add(again, 0);
    auto* margin = new wxBoxSizer(wxHORIZONTAL);
    margin->Add(col, 1, wxEXPAND | wxALL, 32);
    co->Add(margin, 1, wxEXPAND);
    cp->SetSizer(co);
    m_ff_book->AddPage(cp, wxEmptyString);

    // control view
    m_view = new PelagicMachineView(m_ff_book);
    m_ff_book->AddPage(m_view, wxEmptyString);

    v->Add(m_ff_book, 1, wxEXPAND);
    p->SetSizer(v);

    back->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { m_forced_list = true; });
    m_login2->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { PelagicAccount::show_web_login(this); refresh(); });
    again->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { search(); });
    return p;
}

PelagicDeviceHub::Page PelagicDeviceHub::decide(bool has_selected_machine)
{
    const std::string brand = current_is_flashforge() ? "flashforge" : "other";
    if (brand != m_last_brand) {
        m_last_brand = brand;
        m_forced_list = false;
        m_stock       = m_pending_stock;
        m_pending_stock = false;
    } else if (m_pending_stock) {
        m_stock = true;
        m_pending_stock = false;
    }
    if (m_forced_list)
        return Page::List;
    if (brand == "flashforge")
        return Page::Flashforge;
    if (m_stock)
        return Page::Stock;
    return has_selected_machine ? Page::Stock : Page::List;
}

void PelagicDeviceHub::show_page(Page p)
{
    if (p == Page::Stock)
        return;
    const size_t want = p == Page::List ? (m_brand_open.empty() ? 0 : 2) : 1;
    if (m_book->GetSelection() != want)
        m_book->SetSelection(want);
}

bool PelagicDeviceHub::Show(bool show)
{
    if (show) {
        m_timer.Start(1000);
        refresh();
    } else {
        m_timer.Stop();
    }
    return wxPanel::Show(show);
}

void PelagicDeviceHub::search()
{
    if (auto* a = wxGetApp().getAgent())
        a->start_discovery(true, false);
}

void PelagicDeviceHub::connect_selected()
{
    connect_entry(m_entries.empty() ? -1 : 0);
}

void PelagicDeviceHub::show_entry_details(int i)
{
    if (i < 0 || i >= (int) m_entries.size()) return;
    const Entry& e = m_entries[i];
    const ui::ModelInfo* mi = ui::guess_model(e.model.empty() ? e.name : e.model, e.brand.empty() ? (e.cloud ? "Flashforge" : std::string()) : e.brand);
    std::vector<ui::Badge> badges;
    badges.push_back(status_badge(e.cloud, e.status));
    badges.push_back({e.cloud ? PT("Nuvem") : PT("Rede local"), e.cloud ? kCyan : wxColour(0x0F, 0x9B, 0xB0)});
    std::vector<ui::DetailRow> rows;
    rows.push_back({PT("Marca"), !e.brand.empty() ? wxString::FromUTF8(e.brand) : e.cloud ? PT("Flashforge") : (mi ? wxString::FromUTF8(mi->brand) : PT("—"))});
    rows.push_back({PT("Modelo"), wxString::FromUTF8(e.model.empty() && mi ? mi->short_name : e.model)});
    rows.push_back({PT("Endereço IP"), e.ip.empty() ? PT("—") : wxString::FromUTF8(e.ip)});
    rows.push_back({PT("Número de série"), e.serial.empty() ? PT("—") : wxString::FromUTF8(e.serial)});
    std::vector<ui::ConnRow> conns;
    conns.push_back({PT("Conta (nuvem)"), e.cloud ? PT("Conectada") : PT("Não vinculada"), e.cloud ? 2 : 0});
    conns.push_back({PT("Rede local"), e.cloud ? PT("Disponível") : PT("Disponível · pede código"), 2});
    conns.push_back({PT("Câmera"), mi && mi->camera ? PT("Disponível") : PT("Depende do kit"), mi && mi->camera ? 2 : 1});
    const wxString title = machine_title(e.name, mi);
    const int r = ui::show_details(this, title, wxString::FromUTF8(e.model.empty() && mi ? mi->short_name : e.model) + (e.ip.empty() ? wxString() : PT(" · ") + wxString::FromUTF8(e.ip)),
                                   ui::load_cover(mi ? mi->cover : std::string(), 520), badges, rows, conns, wxString(), PT("Abrir controle"));
    if (r == wxID_OK)
        connect_entry(i);
}

namespace {
// Development aid (PELAGIC_DEMO=1): canned cloud printers so the remote view can be reviewed without an account.
RemoteInfo demo_remote_info(const std::string& id)
{
    RemoteInfo r;
    r.found = true; r.online = true; r.live = true;
    if (id == "demo:creality") {
        r.web_url = "https://www.crealitycloud.com"; r.brand = "Creality"; r.title = "K1 Max da oficina"; r.model = "Creality K1 Max";
        r.printing = true; r.file = "engrenagem_planetaria.gcode"; r.progress = 62; r.left_seconds = 2820;
        r.nozzle = 219.6; r.nozzle_target = 220; r.bed = 59.8; r.bed_target = 60; r.light = true; r.state_text = "Imprimindo";
    } else {
        r.web_url = "https://cloud-universe.anycubic.com"; r.brand = "Anycubic"; r.title = "Kobra 3 Combo"; r.model = "Anycubic Kobra 3 Combo";
        r.printing = false; r.has_light = false; r.progress = 0; r.nozzle = 24.1; r.nozzle_target = 0; r.bed = 23.4; r.bed_target = 0; r.state_text = "Pronta";
    }
    return r;
}
} // namespace

void PelagicDeviceHub::connect_entry(int i)
{
    if (i < 0 || i >= (int) m_entries.size())
        return;
    const Entry e = m_entries[i];

    if (e.id.rfind("demo:", 0) == 0) {
        const std::string id = e.id;
        auto* rv = new PelagicRemoteView(this, wxString::FromUTF8(e.brand), [id] { return demo_remote_info(id); },
                                         [](const std::string&) { return std::string("Modo demonstração: nenhum comando é enviado."); }, nullptr);
        rv->Show();
        return;
    }
    if (e.brand == "Anycubic") {
        const std::string id = e.id;
        auto* rv = new PelagicRemoteView(
            this, wxString::FromUTF8("Anycubic"),
            [id]() {
                RemoteInfo r;
                r.brand = "Anycubic";
                r.web_url = "https://cloud-universe.anycubic.com";
                for (auto& d : AnycubicCloud::get().devices())
                    if (d.id == id) {
                        r.found = true; r.title = d.name.empty() ? d.model : d.name; r.model = d.model; r.file = d.file;
                        r.online = d.online; r.printing = d.busy; r.has_light = false;
                        r.progress = d.progress;
                        r.has_temps = d.has_temps;
                        r.nozzle = d.nozzle; r.nozzle_target = d.nozzle_target; r.bed = d.bed; r.bed_target = d.bed_target;
                        r.state_text = !d.online ? "Offline" : (d.busy ? "Imprimindo" : "Pronta");
                    }
                if (!r.found) r.state_text = "Não encontrada";
                return r;
            },
            [id](const std::string& what) {
                for (auto& d : AnycubicCloud::get().devices())
                    if (d.id == id) return AnycubicCloud::get().command(d.id, d.project_id, what);
                return std::string("Impressora não encontrada na conta.");
            },
            [] { AnycubicCloud::get().refresh_devices(); });
        rv->Show();
        return;
    }
    if (e.brand == "Creality") {
        const std::string name = e.id;
        auto* rv = new PelagicRemoteView(
            this, wxString::FromUTF8("Creality"),
            [name]() {
                RemoteInfo r;
                r.brand = "Creality";
                r.web_url = "https://www.crealitycloud.com";
                r.live = CrealityCloud::get().realtime();
                for (auto& d : CrealityCloud::get().devices())
                    if (d.name == name) {
                        r.found = true; r.title = d.alias.empty() ? d.name : d.alias; r.model = d.model; r.file = d.file;
                        r.online = d.online; r.printing = d.printing(); r.paused = d.paused(); r.light = d.light;
                        r.progress = d.progress; r.left_seconds = d.left_seconds;
                        r.nozzle = d.nozzle; r.nozzle_target = d.nozzle_target; r.bed = d.bed; r.bed_target = d.bed_target;
                        r.state_text = !d.online ? "Offline" : (d.printing() ? "Imprimindo" : (d.paused() ? "Pausada" : (d.state == 2 ? "Concluída" : (d.state == 3 ? "Falhou" : (d.state == 4 ? "Parada" : "Pronta")))));
                    }
                if (!r.found) r.state_text = "Não encontrada";
                return r;
            },
            [name](const std::string& what) {
                for (auto& d : CrealityCloud::get().devices())
                    if (d.name == name) return CrealityCloud::get().command(d.tb_id, what);
                return std::string("Impressora não encontrada na conta.");
            },
            [] { CrealityCloud::get().refresh_devices(); });
        rv->Show();
        return;
    }

    if (e.cloud) {
        // Through the account: no LAN access code.
        std::shared_ptr<FlashforgePrinterAgent> ag;
        if (auto* na = wxGetApp().getAgent())
            ag = std::dynamic_pointer_cast<FlashforgePrinterAgent>(na->get_printer_agent());
        if (!ag) {
            // a Flashforge preset is needed so Pelagic talks to the account: pick the one that matches the model
            const ui::ModelInfo* mi = ui::guess_model(e.model.empty() ? e.name : e.model, "Flashforge");
            if (mi && use_model(*mi)) {
                m_pending_connect_id = e.id;
                return;
            }
            if (!mi)
                wxMessageBox(PT("Selecione uma impressora Flashforge no seletor de impressoras da aba Prepare para usar o controle pela conta."),
                             PT("Flashforge"), wxOK | wxICON_INFORMATION, this);
            return;
        }
        if (auto* c = wxGetApp().app_config)
            c->set("pelagic_last_flashforge_dev", e.id); // reconnect to it next time
        // Leave the machine list (it stays up after "← Máquinas"), so the control view shows once connected.
        m_forced_list = false;
        m_brand_open.clear();
        m_found_hint->SetLabel(PT("Conectando pela conta Flashforge…"));
        FlashforgePrinterAgent::CloudTarget t{e.id, e.serial, e.topic, e.name};
        ag->post_task([ag, t] { ag->connect_cloud(t); });
        return;
    }

    auto* dev = wxGetApp().getDeviceManager();
    if (!dev)
        return;
    MachineObject* obj = nullptr;
    for (auto& kv : dev->get_local_machinelist())
        if (kv.first == e.id)
            obj = kv.second;
    if (!obj)
        return;
    // LAN mode: Orca only lists a LAN printer as usable once it has an access code, so ask for it the first time.
    if (obj->get_access_code().empty()) {
        wxPasswordEntryDialog dlg(this,
                                  PT("Digite o código de acesso que aparece na tela da impressora\n(Configurações → Rede → Código de acesso)."),
                                  PT("Código de acesso — ") + wxString::FromUTF8(obj->get_dev_name()));
        if (dlg.ShowModal() != wxID_OK)
            return;
        const std::string code = dlg.GetValue().ToStdString(wxConvUTF8);
        if (code.empty())
            return;
        obj->set_access_code(code, true); // remembered per printer in the app config
    }
    m_found_hint->SetLabel(PT("Conectando…"));
    m_forced_list = false;
    m_pending_stock = !current_is_flashforge();
    wxCommandEvent evt(wxEVT_COMMAND_CHOICE_SELECTED);
    evt.SetString(wxString::FromUTF8(e.id));
    wxPostEvent(m_monitor, evt);
}

void PelagicDeviceHub::add_printer()
{
    wxGetApp().run_wizard(RunReason::RR_USER, StartPage::SP_PRINTERS);
}

void PelagicDeviceHub::rebuild_machines()
{
    for (ui::Flow* g : {m_machine_grid, m_conn_grid}) {
        if (!g) continue;
        g->Clear();
        wxWindow* parent = g;
        for (size_t i = 0; i < m_entries.size(); ++i) {
            const Entry& e = m_entries[i];
            if (g == m_conn_grid && !e.brand.empty()) continue; // the Flashforge picker lists Flashforge and LAN machines only
            auto* t = new ui::Tile(parent, wxSize(300, 250));
            const ui::ModelInfo* mi = ui::guess_model(e.model.empty() ? e.name : e.model, e.brand.empty() ? (e.cloud ? "Flashforge" : std::string()) : e.brand);
            std::vector<ui::Badge> badges;
            badges.push_back({e.cloud ? PT("Nuvem") : PT("Rede local"), e.cloud ? kCyan : wxColour(0x0F, 0x9B, 0xB0)});
            if (mi && mi->camera) badges.push_back({PT("Câmera"), kMist});
            wxString sub = wxString::FromUTF8(e.model.empty() && mi ? mi->short_name : e.model);
            if (!e.ip.empty()) sub += (sub.empty() ? "" : "  ·  ") + wxString::FromUTF8(e.ip);
            wxString sub2 = e.ip.empty() ? (e.cloud ? (e.brand.empty() ? PT("Conta Flashforge") : PT("Conta ") + wxString::FromUTF8(e.brand)) : wxString::FromUTF8(e.model.c_str())) : wxString::FromUTF8(e.ip.c_str());
            if (e.cloud && !e.model.empty() && !e.ip.empty()) sub2 = wxString::FromUTF8(e.model.c_str()) + PT("  ·  ") + sub2;
            t->set(machine_title(e.name, mi), sub2, ui::load_cover(mi ? mi->cover : std::string(), 520), badges, status_badge(e.cloud, e.status));
            const int idx = (int) i;
            t->Bind(wxEVT_BUTTON, [this, idx](wxCommandEvent&) { connect_entry(idx); });
            t->Bind(wxEVT_MENU, [this, idx](wxCommandEvent&) { show_entry_details(idx); });
            
        }
    }
    m_machine_grid->Relayout();
    if (m_conn_grid) m_conn_grid->Relayout();
    const bool none = m_entries.empty();
    m_machine_empty->Show(none);
    if (m_conn_panel) m_conn_panel->Show(none);
    if (m_list_scroll) { m_list_scroll->Layout(); m_list_scroll->FitInside(); }
    if (m_conn_panel && m_conn_panel->GetParent()) m_conn_panel->GetParent()->Layout();
}

void PelagicDeviceHub::refresh()
{
    if (m_hist_rows && m_hist_ver != PelagicNotify::history_version()) rebuild_history();
    auto&      acc = FlashforgeAccount::get();
    const bool in  = acc.logged_in();

    // brand tiles show the account state
    if (!m_ff_account_known || m_ff_account_in != in) {
        m_ff_account_known = true;
        m_ff_account_in    = in;
        rebuild_brands();
    }
    m_ff_login->Show(false);
    m_ff_hint->SetLabel(wxString());
    {   // accounts card
        m_acct_ff_lbl->SetLabel(in ? PT("Conectada: ") + wxString::FromUTF8(acc.profile().nickname.empty() ? acc.profile().email : acc.profile().nickname)
                                   : PT("Sem conta — controle total e câmera, de qualquer lugar"));
        m_acct_ff_btn->SetLabel(in ? PT("Sair") : PT("Entrar…"));
        m_acct_ff_btn->SetKind(in ? ui::Button::Secondary : ui::Button::Primary);
        bool bbl_in = false;
        std::string bbl_name;
        if (wxGetApp().getAgent()) {
            try {
                bbl_in = wxGetApp().is_user_login(BBL_CLOUD_PROVIDER);
                if (bbl_in) bbl_name = wxGetApp().getAgent()->get_user_name(BBL_CLOUD_PROVIDER);
            } catch (...) {}
        }
        const bool bbl_plugin = NetworkAgent::is_network_module_loaded();
        m_acct_bbl_lbl->SetLabel(bbl_in ? PT("Conectada: ") + wxString::FromUTF8(bbl_name)
                                        : (bbl_plugin ? PT("Sem conta — controle total e câmera (usa o plugin da Bambu)")
                                                      : PT("Falta o plugin de rede da Bambu (necessário para a conta, nuvem e câmera)")));
        m_acct_bbl_btn->SetLabel(bbl_in ? PT("Sair") : (bbl_plugin ? PT("Entrar…") : PT("Instalar plugin…")));
        m_acct_bbl_btn->SetKind(bbl_in ? ui::Button::Secondary : ui::Button::Primary);
        auto& cc = CrealityCloud::get();
        const bool cr_in = cc.logged_in();
        if (m_acct_cr_lbl->GetLabel() != PT("Entrando…") || cr_in || !cc.session_expired()) {
            m_acct_cr_lbl->SetLabel(cr_in ? (cc.session_expired() ? PT("Sessão expirada — entre de novo") : PT("Conectada: ") + wxString::FromUTF8(cc.user()) + wxString::Format(PT("  ·  %d impressora(s)"), (int) cc.devices().size()))
                                          : PT("Sem conta — estado ao vivo, pausar, continuar, cancelar e luz"));
            m_acct_cr_btn->SetLabel(cr_in && !cc.session_expired() ? PT("Sair") : PT("Entrar…"));
            m_acct_cr_btn->SetKind(cr_in && !cc.session_expired() ? ui::Button::Secondary : ui::Button::Primary);
        }
    }
    {
        auto& ac = AnycubicCloud::get();
        const bool in = ac.logged_in();
        m_acct_ac_lbl->SetLabel(in ? (ac.session_expired() ? PT("Sessão expirada — entre de novo") : PT("Conectada: ") + wxString::FromUTF8(ac.user()) + wxString::Format(PT("  ·  %d impressora(s)"), (int) ac.devices().size()))
                                   : PT("Experimental — estado, pausar, continuar e cancelar"));
        m_acct_ac_btn->SetLabel(in && !ac.session_expired() ? PT("Sair") : PT("Entrar…"));
        m_acct_ac_btn->SetKind(in && !ac.session_expired() ? ui::Button::Secondary : ui::Button::Primary);
    }
    if (!m_cr_restored) {   // reopen the saved cloud sessions once, in the background
        m_cr_restored = true;
        PelagicNotify::restore_sessions_once();
    }

    // flashforge page
    m_account_lbl->SetLabel(in ? wxString::FromUTF8(acc.profile().nickname.empty() ? acc.profile().email : acc.profile().nickname) : PT("Sem conta conectada"));
    m_login2->Show(!in);

    std::shared_ptr<FlashforgePrinterAgent> ag;
    if (auto* na = wxGetApp().getAgent())
        ag = std::dynamic_pointer_cast<FlashforgePrinterAgent>(na->get_printer_agent());
    const bool connected = ag && ag->is_connected();
    if (m_ff_book->GetSelection() != (connected ? 1u : 0u))
        m_ff_book->SetSelection(connected ? 1 : 0);

    // machines: account devices first, then whatever answered on the LAN
    std::vector<Entry> entries;
    std::set<std::string> cloud_serials;
    for (auto& d : acc.devices()) {
        Entry e;
        e.cloud  = true;
        e.id     = d.id;
        e.serial = d.serial;
        e.topic  = d.topic;
        e.name   = d.name.empty() ? d.model : d.name;
        e.model  = d.model;
        e.status = d.status;
        cloud_serials.insert(d.serial);
        entries.push_back(e);
    }
    if (std::getenv("PELAGIC_DEMO")) {
        Entry a; a.cloud = true; a.brand = "Creality"; a.id = "demo:creality"; a.serial = "demo"; a.name = "K1 Max da oficina"; a.model = "Creality K1 Max"; a.status = "printing";
        Entry b; b.cloud = true; b.brand = "Anycubic"; b.id = "demo:anycubic"; b.serial = "demo"; b.name = "Kobra 3 Combo"; b.model = "Anycubic Kobra 3 Combo"; b.status = "ready";
        entries.push_back(a);
        entries.push_back(b);
    }
    for (auto& d : CrealityCloud::get().devices()) {
        Entry e;
        e.cloud  = true;
        e.brand  = "Creality";
        e.id     = d.name;
        e.serial = d.name;
        e.name   = d.alias.empty() ? d.name : d.alias;
        e.model  = d.model;
        e.status = !d.online ? "offline" : (d.printing() ? "printing" : (d.paused() ? "paused" : "ready"));
        entries.push_back(e);
    }
    for (auto& d : AnycubicCloud::get().devices()) {
        Entry e;
        e.cloud  = true;
        e.brand  = "Anycubic";
        e.id     = d.id;
        e.serial = d.key;
        e.name   = d.name.empty() ? d.model : d.name;
        e.model  = d.model;
        e.status = !d.online ? "offline" : (d.busy ? "printing" : "ready");
        entries.push_back(e);
    }
    if (auto* dev = wxGetApp().getDeviceManager()) {
        for (auto& kv : dev->get_local_machinelist()) {
            MachineObject* o = kv.second;
            if (!o || cloud_serials.count(kv.first))
                continue; // already offered through the account
            // Orca registers a machine on its own from the host written in a vendor preset (for example
            // the example address in the Creality Hi profile), with a placeholder code and the address as
            // its name. It was never added by the user and nothing answers there, so it is not a machine.
            if (o->get_dev_name() == o->get_dev_ip() && o->get_access_code() == "88888888")
                continue;
            Entry e;
            e.id     = kv.first;
            e.serial = kv.first;
            e.name   = o->get_dev_name();
            e.ip     = o->get_dev_ip();
            e.status = "";
            entries.push_back(e);
        }
    }
    if (!(entries == m_entries)) {
        m_entries = entries;
        rebuild_machines();
    }
    // a model chosen from an account machine: connect as soon as the Flashforge agent is up
    if (!m_pending_connect_id.empty() && ag) {
        for (size_t i = 0; i < m_entries.size(); ++i)
            if (m_entries[i].id == m_pending_connect_id) {
                const int idx = (int) i;
                m_pending_connect_id.clear();
                CallAfter([this, idx] { connect_entry(idx); });
                break;
            }
    }
    if (!connected) {
        // Reconnect to the printer used last time, once, as soon as the account lists it.
        if (!m_auto_tried && in && !entries.empty() && current_is_flashforge()) {
            const std::string last = wxGetApp().app_config ? wxGetApp().app_config->get("pelagic_last_flashforge_dev") : std::string();
            for (size_t i = 0; i < m_entries.size() && !last.empty(); ++i)
                if (m_entries[i].cloud && m_entries[i].id == last) {
                    m_auto_tried = true;
                    const int idx = (int) i;
                    CallAfter([this, idx] { connect_entry(idx); });
                    break;
                }
        }
        m_found_hint->SetLabel(entries.empty() ? (in ? PT("Nenhuma impressora na conta nem na rede. Vincule uma na aba Conta do painel.")
                                                      : PT("Entre na conta Flashforge para controlar suas impressoras de qualquer lugar, ou ligue uma na rede local."))
                                               : PT("Impressoras da conta conectam direto. Na rede local, o Pelagic pede o código de acesso na primeira vez."));
    }
    Layout();
}

}} // namespace Slic3r::GUI
