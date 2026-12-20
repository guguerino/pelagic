#include "PelagicDeviceHub.hpp"
#include "GUI_App.hpp"
#include "MainFrame.hpp"
#include "PelagicAccount.hpp"
#include "PelagicUi.hpp"
#include "PelagicMachineFrame.hpp"
#include "ConfigWizard.hpp"
#include "ConfigWizardTypes.hpp"
#include "DeviceManager.hpp"
#include "DeviceCore/DevManager.h"
#include "slic3r/Utils/NetworkAgentFactory.hpp"
#include "slic3r/Utils/FlashforgeAccount.hpp"
#include "slic3r/Utils/FlashforgePrinterAgent.hpp"
#include "slic3r/Utils/NetworkAgent.hpp"
#include "libslic3r/PresetBundle.hpp"

#include <set>
#include <wx/button.h>
#include <wx/listbox.h>
#include <wx/msgdlg.h>
#include <wx/textdlg.h>
#include <wx/simplebook.h>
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

PelagicDeviceHub::PelagicDeviceHub(wxWindow* parent, wxWindow* monitor) : wxPanel(parent), m_monitor(monitor), m_timer(this)
{
    SetBackgroundColour(kAbyss);
    auto* v = new wxBoxSizer(wxVERTICAL);
    m_book = new wxSimplebook(this);
    m_book->SetBackgroundColour(kAbyss);
    m_book->AddPage(build_list_page(m_book), wxEmptyString);
    m_book->AddPage(build_flashforge_page(m_book), wxEmptyString);
    v->Add(m_book, 1, wxEXPAND);
    SetSizer(v);
    Bind(wxEVT_TIMER, [this](wxTimerEvent&) { refresh(); });
}

wxPanel* PelagicDeviceHub::build_list_page(wxWindow* parent)
{
    auto* p = new wxPanel(parent);
    p->SetBackgroundColour(kAbyss);
    auto* outer = new wxBoxSizer(wxVERTICAL);
    outer->AddStretchSpacer();
    auto* col = new wxBoxSizer(wxVERTICAL);
    col->Add(text(p, PT("Selecione sua máquina"), kCyan, 8, true), 0, wxALIGN_CENTER_HORIZONTAL | wxBOTTOM, 6);
    col->Add(text(p, PT("Escolha a marca para abrir o controle. Aqui você também entra na conta ou adiciona uma impressora."), kMist, 0, false, 520),
             0, wxALIGN_CENTER_HORIZONTAL | wxBOTTOM, 18);

    // Flashforge
    auto* ff = card(p, PT("Flashforge"), PT("Plugin oficial incluído. Controle completo pela rede local e pela conta Flashforge."), &m_ff_sub, &m_ff_open,
                    PT("Abrir controle"));
    col->Add(ff, 0, wxEXPAND | wxBOTTOM, 10);
    m_ff_login = new ui::Button(p, PT("Entrar na conta Flashforge…"), ui::Button::Ghost);
    m_ff_hint  = text(p, wxEmptyString, kMist, 0, false, 520);
    col->Add(m_ff_login, 0, wxALIGN_RIGHT | wxBOTTOM, 4);
    col->Add(m_ff_hint, 0, wxBOTTOM, 14);

    // Stock Orca brands
    ui::Button* b1 = nullptr;
    ui::Button* b2 = nullptr;
    col->Add(card(p, PT("Bambu Lab e compatíveis"), PT("Controle padrão do Orca (nuvem Bambu, modo LAN)."), nullptr, &b1, PT("Abrir")), 0,
             wxEXPAND | wxBOTTOM, 10);
    col->Add(card(p, PT("Klipper / Moonraker e outras"), PT("Creality, Qidi, Snapmaker, Anycubic com Rinkhals, OctoPrint, PrusaLink e demais."), nullptr, &b2,
                  PT("Abrir")),
             0, wxEXPAND | wxBOTTOM, 18);

    auto* add = new ui::Button(p, PT("Adicionar impressora…"));
    col->Add(add, 0, wxALIGN_CENTER_HORIZONTAL);

    auto* row = new wxBoxSizer(wxHORIZONTAL);
    row->AddStretchSpacer();
    row->Add(col, 0, wxLEFT | wxRIGHT, 20);
    row->AddStretchSpacer();
    outer->Add(row, 0, wxEXPAND);
    outer->AddStretchSpacer();
    p->SetSizer(outer);

    m_ff_open->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) {
        if (current_is_flashforge()) {
            m_forced_list = false;
        } else {
            wxMessageBox(PT("Para controlar uma Flashforge, escolha uma impressora Flashforge no seletor de impressoras da aba Prepare (ou use \"Adicionar impressora…\")."),
                         PT("Flashforge"), wxOK | wxICON_INFORMATION, this);
            return;
        }
    });
    m_ff_login->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { PelagicAccount::show_web_login(this); refresh(); });
    b1->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { m_stock = true; m_forced_list = false; });
    b2->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { m_stock = true; m_forced_list = false; });
    add->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { add_printer(); });
    return p;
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

    // connect page
    auto* cp = new wxPanel(m_ff_book);
    cp->SetBackgroundColour(kAbyss);
    auto* co = new wxBoxSizer(wxVERTICAL);
    co->AddStretchSpacer();
    auto* col = new wxBoxSizer(wxVERTICAL);
    col->Add(text(cp, PT("Conecte sua impressora Flashforge"), kCyan, 6, true), 0, wxALIGN_CENTER_HORIZONTAL | wxBOTTOM, 8);
    col->Add(text(cp, PT("As impressoras da rede aparecem sozinhas. Escolha uma e conecte com o código de acesso dela."), kMist, 0, false, 480), 0,
             wxALIGN_CENTER_HORIZONTAL | wxBOTTOM, 14);
    m_found = new wxListBox(cp, wxID_ANY, wxDefaultPosition, wxSize(480, 120));
    m_found->SetBackgroundColour(kDeep);
    m_found->SetForegroundColour(kFoam);
    col->Add(m_found, 0, wxALIGN_CENTER_HORIZONTAL | wxBOTTOM, 6);
    m_found_hint = text(cp, wxEmptyString, kMist, 0, false, 480);
    col->Add(m_found_hint, 0, wxALIGN_CENTER_HORIZONTAL | wxBOTTOM, 12);
    auto* row = new wxBoxSizer(wxHORIZONTAL);
    m_connect  = new ui::Button(cp, PT("Conectar"), ui::Button::Primary);
    auto* again = new ui::Button(cp, PT("Procurar de novo"));
    row->Add(m_connect, 0, wxRIGHT, 8);
    row->Add(again, 0);
    col->Add(row, 0, wxALIGN_CENTER_HORIZONTAL);
    co->Add(col, 0, wxALIGN_CENTER_HORIZONTAL);
    co->AddStretchSpacer();
    cp->SetSizer(co);
    m_ff_book->AddPage(cp, wxEmptyString);

    // control view
    m_view = new PelagicMachineView(m_ff_book);
    m_ff_book->AddPage(m_view, wxEmptyString);

    v->Add(m_ff_book, 1, wxEXPAND);
    p->SetSizer(v);

    back->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { m_forced_list = true; });
    m_login2->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { PelagicAccount::show_web_login(this); refresh(); });
    m_connect->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { connect_selected(); });
    m_found->Bind(wxEVT_LISTBOX_DCLICK, [this](wxCommandEvent&) { connect_selected(); });
    again->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { search(); });
    return p;
}

PelagicDeviceHub::Page PelagicDeviceHub::decide(bool has_selected_machine)
{
    const std::string brand = current_is_flashforge() ? "flashforge" : "other";
    if (brand != m_last_brand) {
        m_last_brand = brand;
        m_forced_list = false;
        m_stock       = false;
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
    const size_t want = p == Page::List ? 0 : 1;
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
    int i = m_found->GetSelection();
    if (i == wxNOT_FOUND || i >= (int) m_entries.size())
        return;
    const Entry e = m_entries[i];

    if (e.cloud) {
        // Through the account: no LAN access code.
        std::shared_ptr<FlashforgePrinterAgent> ag;
        if (auto* na = wxGetApp().getAgent())
            ag = std::dynamic_pointer_cast<FlashforgePrinterAgent>(na->get_printer_agent());
        if (!ag) {
            wxMessageBox(PT("Selecione uma impressora Flashforge no seletor de impressoras da aba Prepare para usar o controle pela conta."),
                         PT("Flashforge"), wxOK | wxICON_INFORMATION, this);
            return;
        }
        if (auto* c = wxGetApp().app_config)
            c->set("pelagic_last_flashforge_dev", e.id); // reconnect to it next time
        m_connect->Enable(false);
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
    m_connect->Enable(false);
    m_found_hint->SetLabel(PT("Conectando…"));
    wxCommandEvent evt(wxEVT_COMMAND_CHOICE_SELECTED);
    evt.SetString(wxString::FromUTF8(e.id));
    wxPostEvent(m_monitor, evt);
}

void PelagicDeviceHub::add_printer()
{
    wxGetApp().run_wizard(RunReason::RR_USER, StartPage::SP_PRINTERS);
}

void PelagicDeviceHub::refresh()
{
    auto&      acc = FlashforgeAccount::get();
    const bool in  = acc.logged_in();

    // list page: Flashforge card
    if (m_ff_sub) {
        wxString s = in ? PT("Conectado como ") + wxString::FromUTF8(acc.profile().nickname.empty() ? acc.profile().email : acc.profile().nickname)
                        : PT("Plugin oficial incluído. Entre na conta para vincular impressoras e usar a nuvem.");
        m_ff_sub->SetLabel(s);
        m_ff_sub->Wrap(360);
    }
    m_ff_login->Show(!in);
    m_ff_hint->SetLabel(current_is_flashforge() ? wxString() : PT("Dica: para controlar uma Flashforge, selecione uma impressora Flashforge na aba Prepare."));

    // flashforge page
    m_account_lbl->SetLabel(in ? wxString::FromUTF8(acc.profile().nickname.empty() ? acc.profile().email : acc.profile().nickname) : PT("Sem conta conectada"));
    m_login2->Show(!in);

    std::shared_ptr<FlashforgePrinterAgent> ag;
    if (auto* na = wxGetApp().getAgent())
        ag = std::dynamic_pointer_cast<FlashforgePrinterAgent>(na->get_printer_agent());
    const bool connected = ag && ag->is_connected();
    if (m_ff_book->GetSelection() != (connected ? 1u : 0u))
        m_ff_book->SetSelection(connected ? 1 : 0);

    if (!connected) {
        std::vector<Entry> entries;
        std::set<std::string> cloud_serials;
        for (auto& d : acc.devices()) {
            Entry e;
            e.cloud  = true;
            e.id     = d.id;
            e.serial = d.serial;
            e.topic  = d.topic;
            e.name   = d.name.empty() ? d.model : d.name;
            e.name += "   ·   " + std::string("conta") + (d.status.empty() ? "" : "   ·   " + d.status);
            cloud_serials.insert(d.serial);
            entries.push_back(e);
        }
        if (auto* dev = wxGetApp().getDeviceManager()) {
            for (auto& kv : dev->get_local_machinelist()) {
                MachineObject* o = kv.second;
                if (!o || cloud_serials.count(kv.first))
                    continue; // already offered through the account
                Entry e;
                e.id   = kv.first;
                e.name = o->get_dev_name() + "   ·   " + o->get_dev_ip() + "   ·   rede local (precisa do código)";
                entries.push_back(e);
            }
        }
        if (!(entries == m_entries)) {
            m_entries = entries;
            wxArrayString names;
            for (auto& e : entries)
                names.Add(wxString::FromUTF8(e.name));
            m_found->Set(names);
            if (!entries.empty())
                m_found->SetSelection(0);
        }
        m_connect->Enable(!entries.empty());
        // Reconnect to the printer used last time, once, as soon as the account lists it.
        if (!m_auto_tried && in && !entries.empty() && current_is_flashforge()) {
            const std::string last = wxGetApp().app_config ? wxGetApp().app_config->get("pelagic_last_flashforge_dev") : std::string();
            for (size_t i = 0; i < m_entries.size() && !last.empty(); ++i)
                if (m_entries[i].cloud && m_entries[i].id == last) {
                    m_auto_tried = true;
                    m_found->SetSelection((int) i);
                    CallAfter([this] { connect_selected(); });
                    break;
                }
        }
        m_found_hint->SetLabel(entries.empty() ? (in ? PT("Nenhuma impressora na conta nem na rede. Vincule uma na aba Conta do painel.")
                                                      : PT("Entre na conta Flashforge para controlar suas impressoras de qualquer lugar, ou ligue uma na rede local."))
                                               : PT("Escolha a impressora e clique em Conectar."));
    }
    Layout();
}

}} // namespace Slic3r::GUI
