#include <cstdlib>
#include "PelagicAccount.hpp"
#include "GUI_App.hpp"
#include "slic3r/Utils/FlashforgeAccount.hpp"
#include "slic3r/Utils/AnycubicCloud.hpp"
#include "slic3r/Utils/CrealityCloud.hpp"
#include "slic3r/Utils/FlashforgePrinterAgent.hpp"
#include "slic3r/Utils/NetworkAgent.hpp"
#include "slic3r/GUI/Widgets/WebView.hpp"
#include <nlohmann/json.hpp>
#include <wx/webview.h>

#include <wx/button.h>
#include <wx/checkbox.h>
#include <wx/dialog.h>
#include <wx/listctrl.h>
#include <wx/msgdlg.h>
#include <wx/notebook.h>
#include <wx/sizer.h>
#include <wx/stattext.h>
#include <wx/textctrl.h>
#include <wx/timer.h>
#include <wx/weakref.h>

#include <atomic>
#include <algorithm>
#include <functional>
#include <memory>
#include <thread>

namespace Slic3r { namespace GUI {

namespace {
const wxColour kAbyss(0x04, 0x14, 0x1D), kDeep(0x0B, 0x3B, 0x4D), kCyan(0x5B, 0xE6, 0xD6), kFoam(0xF2, 0xFF, 0xFD), kMist(0x9F, 0xD9, 0xD3);
wxString PT(const char* u) { return wxString::FromUTF8(u); }

const char* kPromptKey = "pelagic_flashforge_login_prompt"; // "0" = do not ask at startup

wxString state_pt(const std::string& s)
{
    if (s == "ready") return PT("Pronta");
    if (s == "busy") return PT("Ocupada");
    if (s == "printing") return PT("Imprimindo");
    if (s == "heating") return PT("Aquecendo");
    if (s == "pause" || s == "pausing") return PT("Pausada");
    if (s == "error") return PT("Erro");
    if (s == "completed") return PT("Concluída");
    if (s == "calibrate_doing") return PT("Calibrando");
    if (s == "cancel" || s == "canceling") return PT("Cancelada");
    return s.empty() ? PT("Offline") : wxString::FromUTF8(s);
}

// ------------------------------------------------------------------------------------------
class LoginDialog : public wxDialog
{
public:
    explicit LoginDialog(wxWindow* parent) : wxDialog(parent, wxID_ANY, PT("Entrar na conta Flashforge"), wxDefaultPosition, wxSize(460, -1))
    {
        SetBackgroundColour(kAbyss);
        SetForegroundColour(kFoam);
        auto* v = new wxBoxSizer(wxVERTICAL);
        auto* t = new wxStaticText(this, wxID_ANY, PT("Conta Flashforge"));
        auto  f = t->GetFont();
        f.SetPointSize(f.GetPointSize() + 5);
        f.SetWeight(wxFONTWEIGHT_BOLD);
        t->SetFont(f);
        t->SetForegroundColour(kCyan);
        v->Add(t, 0, wxALL, 14);
        auto* info = new wxStaticText(this, wxID_ANY,
            PT("Use a mesma conta do Flash Studio. A senha vai direto para o plugin oficial da Flashforge e não é guardada; "
               "só a sessão fica no chaveiro do sistema."));
        info->SetForegroundColour(kMist);
        info->Wrap(420);
        v->Add(info, 0, wxLEFT | wxRIGHT | wxBOTTOM, 14);

        m_nb = new wxNotebook(this, wxID_ANY);
        m_nb->SetBackgroundColour(kAbyss);
        auto* pw = new wxPanel(m_nb);
        pw->SetBackgroundColour(kAbyss);
        auto* pv = new wxBoxSizer(wxVERTICAL);
        pv->Add(label(pw, PT("Telefone ou e-mail")), 0, wxTOP | wxLEFT, 10);
        m_user = new wxTextCtrl(pw, wxID_ANY);
        pv->Add(m_user, 0, wxEXPAND | wxALL, 8);
        pv->Add(label(pw, PT("Senha")), 0, wxLEFT, 10);
        m_pass = new wxTextCtrl(pw, wxID_ANY, wxEmptyString, wxDefaultPosition, wxDefaultSize, wxTE_PASSWORD | wxTE_PROCESS_ENTER);
        pv->Add(m_pass, 0, wxEXPAND | wxALL, 8);
        pw->SetSizer(pv);
        m_nb->AddPage(pw, PT("Senha"));

        auto* ps = new wxPanel(m_nb);
        ps->SetBackgroundColour(kAbyss);
        auto* sv = new wxBoxSizer(wxVERTICAL);
        sv->Add(label(ps, PT("Telefone")), 0, wxTOP | wxLEFT, 10);
        m_phone = new wxTextCtrl(ps, wxID_ANY);
        sv->Add(m_phone, 0, wxEXPAND | wxALL, 8);
        sv->Add(label(ps, PT("Código recebido por SMS")), 0, wxLEFT, 10);
        auto* row = new wxBoxSizer(wxHORIZONTAL);
        m_code = new wxTextCtrl(ps, wxID_ANY, wxEmptyString, wxDefaultPosition, wxDefaultSize, wxTE_PROCESS_ENTER);
        m_send = new wxButton(ps, wxID_ANY, PT("Enviar código"));
        row->Add(m_code, 1, wxRIGHT, 8);
        row->Add(m_send, 0);
        sv->Add(row, 0, wxEXPAND | wxALL, 8);
        ps->SetSizer(sv);
        m_nb->AddPage(ps, PT("Código SMS"));
        v->Add(m_nb, 0, wxEXPAND | wxLEFT | wxRIGHT, 10);

        m_social = new wxButton(this, wxID_ANY, PT("Entrar com Google, Apple ou outro método…"));
        v->Add(m_social, 0, wxEXPAND | wxLEFT | wxRIGHT | wxTOP, 10);

        m_ask = new wxCheckBox(this, wxID_ANY, PT("Perguntar ao abrir o Pelagic"));
        m_ask->SetForegroundColour(kFoam);
        m_ask->SetValue(true);
        v->Add(m_ask, 0, wxALL, 12);

        m_msg = new wxStaticText(this, wxID_ANY, wxEmptyString);
        m_msg->SetForegroundColour(wxColour(0xFF, 0x8C, 0x7A));
        v->Add(m_msg, 0, wxLEFT | wxRIGHT, 14);

        auto* bs = new wxBoxSizer(wxHORIZONTAL);
        m_later = new wxButton(this, wxID_CANCEL, PT("Agora não"));
        m_go    = new wxButton(this, wxID_OK, PT("Entrar"));
        m_go->SetDefault();
        bs->AddStretchSpacer();
        bs->Add(m_later, 0, wxRIGHT, 8);
        bs->Add(m_go, 0);
        v->Add(bs, 0, wxEXPAND | wxALL, 14);
        SetSizerAndFit(v);
        CentreOnParent();

        auto last = FlashforgeAccount::get().last_user();
        if (!last.empty()) {
            m_user->SetValue(wxString::FromUTF8(last));
            m_phone->SetValue(wxString::FromUTF8(last));
        }

        m_go->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { do_login(); });
        m_pass->Bind(wxEVT_TEXT_ENTER, [this](wxCommandEvent&) { do_login(); });
        m_code->Bind(wxEVT_TEXT_ENTER, [this](wxCommandEvent&) { do_login(); });
        m_send->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { do_send(); });
        m_social->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) {
            if (PelagicAccount::show_web_login(this)) {
                save_pref();
                EndModal(wxID_OK);
            }
        });
        m_later->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { save_pref(); EndModal(wxID_CANCEL); });
    }

private:
    static wxStaticText* label(wxWindow* p, const wxString& s)
    {
        auto* l = new wxStaticText(p, wxID_ANY, s);
        l->SetForegroundColour(kFoam);
        return l;
    }
    void save_pref()
    {
        if (auto* c = wxGetApp().app_config)
            c->set(kPromptKey, m_ask->GetValue() ? "1" : "0");
    }
    void busy(bool b, const wxString& text = wxEmptyString)
    {
        m_go->Enable(!b);
        m_send->Enable(!b);
        m_msg->SetForegroundColour(b ? kMist : wxColour(0xFF, 0x8C, 0x7A));
        m_msg->SetLabel(text);
        m_msg->Show(!text.empty());
        Layout();
    }
    void do_send()
    {
        const std::string phone = m_phone->GetValue().ToStdString(wxConvUTF8);
        busy(true, PT("Enviando o código…"));
        wxWeakRef<LoginDialog> self(this);
        std::thread([self, phone]() {
            std::string err = FlashforgeAccount::get().send_sms_code(phone);
            wxGetApp().CallAfter([self, err]() {
                if (!self)
                    return;
                self->busy(false);
                self->m_msg->SetForegroundColour(err.empty() ? kMist : wxColour(0xFF, 0x8C, 0x7A));
                self->m_msg->SetLabel(err.empty() ? PT("Código enviado. Confira o SMS.") : wxString::FromUTF8(err));
                self->Layout();
            });
        }).detach();
    }
    void do_login()
    {
        const bool        sms  = m_nb->GetSelection() == 1;
        const std::string user = (sms ? m_phone : m_user)->GetValue().ToStdString(wxConvUTF8);
        const std::string cred = (sms ? m_code : m_pass)->GetValue().ToStdString(wxConvUTF8);
        busy(true, PT("Entrando…"));
        wxWeakRef<LoginDialog> self(this);
        std::thread([self, sms, user, cred]() {
            auto&       acc = FlashforgeAccount::get();
            std::string err = sms ? acc.login_sms(user, cred) : acc.login_password(user, cred);
            wxGetApp().CallAfter([self, err]() {
                if (!self)
                    return;
                if (err.empty()) {
                    self->m_pass->Clear();
                    self->save_pref();
                    self->EndModal(wxID_OK);
                } else {
                    self->busy(false);
                    self->m_msg->SetLabel(wxString::FromUTF8(err));
                    self->m_msg->Wrap(420);
                    self->Layout();
                }
            });
        }).detach();
    }

    wxNotebook*   m_nb{};
    wxTextCtrl *  m_user{}, *m_pass{}, *m_phone{}, *m_code{};
    wxButton *    m_send{}, *m_go{}, *m_later{}, *m_social{};
    wxCheckBox*   m_ask{};
    wxStaticText* m_msg{};
};


namespace {
// Shared by the two "brand's own page" sign-ins: a short instruction strip on top and a Cancel button below.
wxWindow* make_steps_banner(wxWindow* parent, const std::vector<wxString>& lines, const wxString& warn, const wxString& domain, const wxString& note)
{
    auto* p = new wxPanel(parent);
    p->SetBackgroundColour(kDeep);
    auto* s = new wxBoxSizer(wxVERTICAL);
    bool first = true;
    for (const auto& l : lines) {
        auto* t = new wxStaticText(p, wxID_ANY, l);
        // first line = what to do (bold); the rest is secondary and quieter
        t->SetForegroundColour(first ? kFoam : wxColour(0xC8, 0xF0, 0xEA));
        if (first) t->SetFont(pelagic_ui::font_of(t, 1, true));
        t->Wrap(std::min(parent->FromDIP(640), std::max(260, parent->GetSize().x - 50))); // never wider than the window
        s->Add(t, 0, wxLEFT | wxRIGHT | wxTOP, 10);
        first = false;
    }
    if (!warn.empty()) {
        auto* w = new wxStaticText(p, wxID_ANY, warn);
        w->SetForegroundColour(wxColour(0xF5, 0xB9, 0x4A));
        w->Wrap(std::min(parent->FromDIP(640), std::max(260, parent->GetSize().x - 50)));
        s->Add(w, 0, wxLEFT | wxRIGHT | wxTOP, 10);
    }
    // Where the page really comes from, so nobody has to wonder whether it is the brand's own site.
    auto* d = new wxStaticText(p, wxID_ANY, wxString::FromUTF8("\xF0\x9F\x94\x92 ") + domain + wxString::FromUTF8("  \xC2\xB7  ") + note);
    d->SetForegroundColour(wxColour(0xC8, 0xF0, 0xEA));
    s->Add(d, 0, wxALL, 12);
    p->SetSizer(s);
    return p;
}
void add_footer(wxDialog* dlg, wxBoxSizer* v, wxStaticText*& status, const wxString& text, std::function<void()> reload = {})
{
    auto* row = new wxBoxSizer(wxHORIZONTAL);
    status = new wxStaticText(dlg, wxID_ANY, text);
    status->SetForegroundColour(kMist);
    auto* cancel = new pelagic_ui::Button(dlg, PT("Cancelar"), pelagic_ui::Button::Ghost);
    cancel->Bind(wxEVT_BUTTON, [dlg](wxCommandEvent&) { dlg->EndModal(wxID_CANCEL); });
    row->Add(status, 1, wxALIGN_CENTER_VERTICAL | wxLEFT, 12);
    if (reload) {
        auto* again = new pelagic_ui::Button(dlg, PT("Recarregar"), pelagic_ui::Button::Ghost);
        again->Bind(wxEVT_BUTTON, [reload](wxCommandEvent&) { reload(); });
        row->Add(again, 0, wxTOP | wxBOTTOM, 10);
    }
    row->Add(cancel, 0, wxALL, 10);
    v->Add(row, 0, wxEXPAND);
}
// What the footer says while the brand's page loads, once it is up, and when it could not be reached.
void load_state(wxStaticText* st, int state, const wxString& ready)
{
    if (!st) return;
    st->SetForegroundColour(state == 2 ? wxColour(0xF5, 0xB9, 0x4A) : kMist);
    st->SetLabel(state == 0 ? PT("Carregando a página… isso pode levar alguns segundos.")
                 : state == 1 ? ready
                              : PT("Não foi possível abrir a página. Confira a internet e clique em Recarregar."));
}
void tour_autoclose(wxDialog* dlg)
{
    if (!std::getenv("PELAGIC_TOUR")) return;
    // A weak reference, not a timer bound to the dialog: the dialogs live on the stack and other timers (Anycubic polls
    // every 1.5 s) share the same event type, so a dialog-owned timer would close early or fire on a dead object.
    wxWeakRef<wxDialog> weak(dlg);
    auto*               t = new wxTimer(); // no owner: nothing to outlive; deleted right after it fires
    t->Bind(wxEVT_TIMER, [t, weak](wxTimerEvent&) {
        if (weak && weak->IsModal()) weak->EndModal(wxID_CANCEL);
        wxTheApp->CallAfter([t] { delete t; });
    });
    t->StartOnce(11000);
}
} // namespace

// ------------------------------------------------------------------------------------------
// Web login: the page Flash Studio shows for "Login/Register" (it hosts the Google/Apple/... buttons).
// The page hands the tokens to the app through the "wx" script handler: {"command":"homepage_get_token",
// "data":{"access_token","refresh_token","expires_in","start_time"}}. Tokens are never logged.
// ------------------------------------------------------------------------------------------
class WebLoginDialog : public wxDialog
{
public:
    explicit WebLoginDialog(wxWindow* parent)
        : wxDialog(parent, wxID_ANY, PT("Flashforge · página de login"), wxDefaultPosition, wxSize(820, 800), wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER)
    {
        SetBackgroundColour(kAbyss);
        auto* v = new wxBoxSizer(wxVERTICAL);
        v->Add(make_steps_banner(this,
                                 {PT("Entre na sua conta Flashforge, na janela de login abaixo."),
                                  PT("1.  Digite o e-mail e a senha."),
                                  PT("2.  Marque a caixinha \"Read and Agree to Accept\" (aceitar os termos)."),
                                  PT("3.  Clique em Login. Esta janela fecha sozinha."),
                                  PT("A página está em inglês; ignore o resto dela. Se o login não aparecer, clique em \"Login/Register\" no canto superior esquerdo.")},
                                 wxEmptyString, "desktop.voxelshare.com", PT("VoxelShare, a nuvem oficial da Flashforge")),
                 0, wxEXPAND);
        const wxString url = wxString::FromUTF8("https://desktop.voxelshare.com/en/home-desktop");
#ifdef __WXOSX__
        // The VoxelShare page picks its OAuth client from the user agent: "Orca-Flashforge" means "desktop software",
        // which uses the same client as the official plugin, so the tokens it hands back can be refreshed by the plugin.
        // A private (non-persistent) web view: it never keeps a previous session, so the page always shows the
        // signed-out state and the sign-in modal can be opened straight away, without any "log out".
        {
            wxWebViewConfiguration cfg = wxWebView::NewConfiguration();
            cfg.EnablePersistentStorage(false);
            m_browser = wxWebView::New(cfg);
            if (m_browser) {
                m_browser->SetUserAgent(wxString::Format("Mozilla/5.0 (Macintosh; Intel Mac OS X 10_15_7) AppleWebKit/605.1.15 (KHTML, like Gecko) "
                                                         "Pelagic/%s (Orca-Flashforge compatible; %s) BBL-Language/en",
                                                         wxGetApp().get_bbl_client_version(), wxGetApp().dark_mode() ? "dark" : "light"));
                m_browser->Create(this, wxID_ANY, url, wxDefaultPosition, wxDefaultSize, wxBORDER_NONE);
                m_browser->AddScriptMessageHandler("wx");
            }
        }
#else
        m_browser = WebView::CreateWebView(this, url);
#endif
        if (!m_browser) {
            auto* t = new wxStaticText(this, wxID_ANY, PT("Não foi possível criar o navegador embutido."));
            v->Add(t, 1, wxALL, 20);
        } else {
            v->Add(m_browser, 1, wxEXPAND);
            m_browser->Bind(wxEVT_WEBVIEW_SCRIPT_MESSAGE_RECEIVED, &WebLoginDialog::on_message, this);
            m_browser->Bind(wxEVT_WEBVIEW_LOADED, &WebLoginDialog::on_loaded, this);
        }
        add_footer(this, v, m_status, PT("Carregando a página… isso pode levar alguns segundos."), [this] { if (m_browser) m_browser->Reload(); });
        if (m_browser)
            m_browser->Bind(wxEVT_WEBVIEW_ERROR, [this](wxWebViewEvent& e) { load_state(m_status, 2, wxEmptyString); e.Skip(); });
        SetSizer(v);
        CentreOnParent();
        tour_autoclose(this);
    }

private:
    // The page only hands a token to the app when the user signs in, hence the private web view above.
    void on_loaded(wxWebViewEvent&)
    {
        if (!m_browser || m_tried_logout)
            return;
        m_tried_logout = true;
        // Straight to the sign-in modal: press "Login/Register" as soon as the page has drawn it.
        m_browser->RunScriptAsync(wxString::FromUTF8(
            "(function(){var n=0;var t=setInterval(function(){n++;"
            "var els=[].slice.call(document.querySelectorAll('button,a,span,div,li'));"
            "function f(re){return els.filter(function(e){return e.children.length===0&&re.test((e.textContent||'').trim());})[0];}"
            "var li=f(/^Login\\s*\\/\\s*Register$/i);"
            "if(li){li.click();clearInterval(t);"
            "try{window.wx.postMessage(JSON.stringify({command:'page_ready'}));}catch(e){}"
            // Inside the desktop app the page waits for the host to say where the user is; without an answer it assumes
            // China (phone login only, no Google/Apple/Facebook). Answer like the official client does for a non-China user.
            "var k=0;var r=setInterval(function(){k++;try{window.postMessage({command:'set_user_region',region:'EN'},'*');}catch(e){}if(k>=6)clearInterval(r);},700);"
            "return;}"
            "if(n>40){clearInterval(t);try{window.wx.postMessage(JSON.stringify({command:'page_slow'}));}catch(e){}}},500);})()"));
    }

    void on_message(wxWebViewEvent& evt)
    {
        std::string msg = evt.GetString().ToStdString(wxConvUTF8);
        nlohmann::json j = nlohmann::json::parse(msg, nullptr, false);
        if (j.is_discarded() || !j.is_object())
            return;
        const std::string cmd = j.value("command", std::string());
        BOOST_LOG_TRIVIAL(info) << "PelagicAccount web login: command=" << cmd; // never the payload
        // The page tells us when it has really drawn (the "loaded" event alone fires before a script-built page shows anything).
        if (cmd == "page_ready") { load_state(m_status, 1, PT("Aguardando você entrar…")); return; }
        if (cmd == "page_slow") { load_state(m_status, 2, wxEmptyString); return; }
        if (cmd != "homepage_get_token" || !j.contains("data") || !j["data"].is_object())
            return;
        const auto&  d       = j["data"];
        std::string  access  = d.value("access_token", std::string());
        std::string  refresh = d.value("refresh_token", std::string());
        int          expires = d.value("expires_in", 0);
        if (access.empty() || refresh.empty())
            return;
        if (m_busy.exchange(true))
            return;
        m_status->SetLabel(PT("Conta verificada. Conectando as suas impressoras…"));
        wxWeakRef<WebLoginDialog> self(this);
        std::thread([self, access, refresh, expires]() {
            std::string err = FlashforgeAccount::get().login_with_token(access, refresh, expires);
            wxGetApp().CallAfter([self, err]() {
                if (!self)
                    return;
                if (err.empty()) {
                    self->EndModal(wxID_OK);
                } else {
                    self->m_busy = false;
                    self->m_status->SetLabel(wxString::FromUTF8(err));
                }
            });
        }).detach();
    }

    wxWebView*        m_browser{};
    bool              m_tried_logout{false};
    wxStaticText*     m_status{};
    std::atomic<bool> m_busy{false};
};
} // namespace


namespace {
const wxColour kCardBg(0x0A, 0x22, 0x2E), kTideC(0x84, 0xB4, 0xBA), kWarnC(0xF5, 0xB9, 0x4A), kBadC(0xFF, 0x6B, 0x6B);

// One look for every "sign in" step: who you are signing in to, what it gives you, where the password goes, and one
// obvious button. Written for people who are not technical: short sentences, no jargon, errors that say what to do.
class Sheet : public wxDialog
{
public:
    Sheet(wxWindow* parent, const wxString& title, const wxString& headline, const wxString& lead, const std::vector<wxString>& points,
          const wxString& go_label, const wxString& later_label = PT("Agora não"))
        : wxDialog(parent, wxID_ANY, title, wxDefaultPosition, wxDefaultSize, wxDEFAULT_DIALOG_STYLE)
    {
        SetBackgroundColour(kAbyss);
        m_root = new wxBoxSizer(wxVERTICAL);
        auto* head = new wxBoxSizer(wxHORIZONTAL);
        head->Add(new pelagic_ui::Illustration(this, pelagic_ui::Illustration::AccountKind, 84), 0, wxALL | wxALIGN_CENTER_VERTICAL, 16);
        auto* tv = new wxBoxSizer(wxVERTICAL);
        auto* h  = new wxStaticText(this, wxID_ANY, headline);
        h->SetFont(pelagic_ui::font_of(h, 5, true));
        h->SetForegroundColour(kFoam);
        auto* l = new wxStaticText(this, wxID_ANY, lead);
        l->SetForegroundColour(kMist);
        l->Wrap(FromDIP(350));
        tv->Add(h, 0, wxBOTTOM, 6);
        tv->Add(l, 0);
        head->Add(tv, 1, wxALIGN_CENTER_VERTICAL | wxRIGHT, 16);
        m_root->Add(head, 0, wxEXPAND);

        auto* card = pelagic_ui::make_card(this);
        auto* cv   = new wxBoxSizer(wxVERTICAL);
        for (const auto& p : points) {
            auto* r  = new wxBoxSizer(wxHORIZONTAL);
            // "~text" is a note (info icon), anything else is something the user gets (check mark)
            const bool note = !p.empty() && p[0] == '~';
            auto* ck = new wxStaticText(card, wxID_ANY, wxString::FromUTF8(note ? "\xE2\x93\x98" : "\xE2\x9C\x93"));
            ck->SetForegroundColour(note ? kMist : kCyan);
            ck->SetFont(pelagic_ui::font_of(ck, 2, true));
            ck->SetMinSize(wxSize(FromDIP(22), -1)); // same column for check and info, so the texts line up
            auto* t = new wxStaticText(card, wxID_ANY, note ? p.Mid(1) : p);
            t->SetForegroundColour(kFoam);
            t->Wrap(FromDIP(440));
            r->Add(ck, 0, wxRIGHT, 8);
            r->Add(t, 1);
            cv->Add(r, 0, wxEXPAND | wxBOTTOM, 8);
        }
        auto* cp = new wxBoxSizer(wxVERTICAL);
        cp->Add(cv, 1, wxEXPAND | wxALL, 14);
        card->SetSizer(cp);
        m_root->Add(card, 0, wxEXPAND | wxLEFT | wxRIGHT, 20);

        m_body = new wxBoxSizer(wxVERTICAL);
        m_root->Add(m_body, 0, wxEXPAND | wxLEFT | wxRIGHT | wxTOP, 20);

        m_msg = new wxStaticText(this, wxID_ANY, wxEmptyString);
        m_msg->SetForegroundColour(kBadC);
        m_msg->Hide(); // shown only when there is something to say, so it leaves no empty gap
        m_root->Add(m_msg, 0, wxLEFT | wxRIGHT | wxTOP, 20);

        auto* bs = new wxBoxSizer(wxHORIZONTAL);
        m_later  = new pelagic_ui::Button(this, later_label, pelagic_ui::Button::Ghost);
        m_go     = new pelagic_ui::Button(this, go_label, pelagic_ui::Button::Primary);
        m_go->SetMinSize(wxSize(FromDIP(180), FromDIP(40)));
        m_later->SetMinSize(wxSize(FromDIP(110), FromDIP(40)));
        bs->AddStretchSpacer();
        bs->Add(m_later, 0, wxRIGHT, 10);
        bs->Add(m_go, 0);
        m_root->Add(bs, 0, wxEXPAND | wxALL, 20);
        m_later->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { EndModal(wxID_CANCEL); });
    }

    // In the UI tour the sheet closes by itself once its screenshot has been taken.
    void finish()
    {
        SetSizerAndFit(m_root);
        CentreOnParent();
        tour_autoclose(this);
    }

    void bind_go(std::function<void()> fn) { m_go->Bind(wxEVT_BUTTON, [fn](wxCommandEvent&) { fn(); }); }

protected:
    wxTextCtrl* add_field(const wxString& label, const wxString& hint, bool password)
    {
        auto* l = new wxStaticText(this, wxID_ANY, label);
        l->SetForegroundColour(kMist);
        m_body->Add(l, 0, wxBOTTOM, 4);
        wxWindow* frame = nullptr;
        auto*     t     = make_input(password, hint, frame);
        m_body->Add(frame, 0, wxEXPAND | wxBOTTOM, 14);
        return t;
    }
    // A text field inside a thin teal frame, so it reads as part of the palette instead of a grey system control.
    wxTextCtrl* make_input(bool password, const wxString& hint, wxWindow*& frame)
    {
        auto* f = new wxPanel(this);
        f->SetBackgroundColour(wxColour(0x2A, 0x6E, 0x7C));
        auto* in = new wxPanel(f); // inner pad in the field colour, so the text sits in the middle of the box
        in->SetBackgroundColour(kDeep);
        auto* t = new wxTextCtrl(in, wxID_ANY, wxEmptyString, wxDefaultPosition, wxSize(FromDIP(380), -1),
                                 (password ? wxTE_PASSWORD : 0) | wxTE_PROCESS_ENTER | wxBORDER_NONE);
        t->SetHint(hint);
        t->SetBackgroundColour(kDeep);
        t->SetForegroundColour(kFoam);
        auto* is = new wxBoxSizer(wxVERTICAL);
        is->Add(t, 1, wxEXPAND | wxALL, FromDIP(9));
        in->SetSizer(is);
        auto* fs = new wxBoxSizer(wxVERTICAL);
        fs->Add(in, 1, wxEXPAND | wxALL, 1);
        f->SetSizer(fs);
        frame = f;
        return t;
    }
    void say(const wxString& text, const wxColour& colour)
    {
        m_msg->SetForegroundColour(colour);
        m_msg->SetLabel(text);
        m_msg->Wrap(FromDIP(480));
        Layout();
        Fit();
    }
    wxBoxSizer*             m_root{};
    wxBoxSizer*             m_body{};
    wxStaticText*           m_msg{};
    pelagic_ui::Button *    m_go{}, *m_later{};
};

// "Before you sign in": what is about to happen, in plain words. Shown before the brand's own web page opens.
bool show_intro(wxWindow* parent, const wxString& brand, const wxString& lead, const std::vector<wxString>& points, const wxString& go)
{
    Sheet dlg(parent, PT("Entrar na conta ") + brand, PT("Entrar na conta ") + brand, lead, points, go);
    dlg.bind_go([&dlg] { dlg.EndModal(wxID_OK); });
    dlg.finish();
    return dlg.ShowModal() == wxID_OK;
}
} // namespace

namespace {
// Creality: Creality's own sign-in page (id.creality.com) in a private web view. It offers Google, Apple, Facebook and
// X as well as e-mail; once the user has signed in the page keeps the session in cookies (__CXY_TOKEN_/__CXY_UID_,
// and "id-application"), which are read here. Nothing is logged.
class CrealityWebDialog : public wxDialog
{
public:
    CrealityWebDialog(wxWindow* parent, bool china)
        : wxDialog(parent, wxID_ANY, PT("Creality · página de login"), wxDefaultPosition, wxSize(560, 780), wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER),
          m_timer(this), m_china(china)
    {
        SetBackgroundColour(kAbyss);
        auto* v = new wxBoxSizer(wxVERTICAL);
        const std::string host = china ? "id.creality.cn" : "id.creality.com";
        v->Add(make_steps_banner(this,
                                 {PT("Entre na sua conta Creality, na página abaixo."),
                                  PT("Use o e-mail e a senha, ou um dos ícones: Google, Facebook, Apple ou X."),
                                  PT("Esta janela fecha sozinha quando você entrar. Se a página demorar, clique em Recarregar.")},
                                 wxEmptyString, host, PT("Central de contas oficial da Creality")),
                 0, wxEXPAND);
        const wxString url = wxString::FromUTF8("https://" + host + "/");
#ifdef __WXOSX__
        wxWebViewConfiguration cfg = wxWebView::NewConfiguration();
        cfg.EnablePersistentStorage(false); // private: never reuses an older session
        m_browser = wxWebView::New(cfg);
        if (m_browser) {
            m_browser->Create(this, wxID_ANY, url, wxDefaultPosition, wxDefaultSize, wxBORDER_NONE);
            m_browser->AddScriptMessageHandler("wx");
        }
#else
        m_browser = WebView::CreateWebView(this, url);
#endif
        if (!m_browser) {
            v->Add(new wxStaticText(this, wxID_ANY, PT("Não foi possível criar o navegador embutido.")), 1, wxALL, 20);
        } else {
            m_cover = new wxPanel(this);
            m_cover->SetBackgroundColour(kAbyss);
            auto* cs = new wxBoxSizer(wxVERTICAL);
            m_cover_text = new wxStaticText(m_cover, wxID_ANY, PT("Abrindo a página da Creality…"), wxDefaultPosition, wxDefaultSize, wxALIGN_CENTRE_HORIZONTAL);
            m_cover_text->SetForegroundColour(kMist);
            m_cover_text->SetFont(pelagic_ui::font_of(m_cover_text, 2, false));
            cs->AddStretchSpacer();
            cs->Add(m_cover_text, 0, wxALIGN_CENTER_HORIZONTAL);
            cs->AddStretchSpacer();
            m_cover->SetSizer(cs);
            v->Add(m_cover, 1, wxEXPAND);
            v->Add(m_browser, 1, wxEXPAND);
            m_browser->Hide();
            m_browser->Bind(wxEVT_WEBVIEW_SCRIPT_MESSAGE_RECEIVED, &CrealityWebDialog::on_message, this);
            Bind(wxEVT_TIMER, [this](wxTimerEvent&) { poll(); });
            m_timer.Start(1500);
        }
        add_footer(this, v, m_status, PT("Carregando a página… isso pode levar alguns segundos."), [this] { m_polls = 0; if (m_browser) m_browser->Reload(); });
        if (m_browser)
            m_browser->Bind(wxEVT_WEBVIEW_ERROR, [this](wxWebViewEvent& e) {
                load_state(m_status, 2, wxEmptyString);
                if (m_cover_text) { m_cover_text->SetLabel(PT("Não foi possível abrir a página da Creality.")); m_cover->Layout(); }
                e.Skip();
            });
        SetSizer(v);
        CentreOnParent();
        tour_autoclose(this);
    }
    ~CrealityWebDialog() override { m_timer.Stop(); }

private:
    void show_page()
    {
        if (!m_cover || !m_browser) return;
        m_cover->Hide();
        m_browser->Show();
        Layout();
        m_cover = nullptr;
        m_cover_text = nullptr;
    }
    void poll()
    {
        if (++m_polls == 14 && !m_ready) { load_state(m_status, 2, wxEmptyString); show_page(); }
        if (m_browser && !m_done)
            m_browser->RunScriptAsync(wxString::FromUTF8(
                "try{if(document.querySelectorAll('input').length>0)window.wx.postMessage(JSON.stringify({command:'page_ready'}));}catch(e){}"
                "try{function ck(n){var m=document.cookie.match(new RegExp('(?:^|; )'+n+'=([^;]*)'));return m?decodeURIComponent(m[1]):'';}"
                "var t=ck('__CXY_TOKEN_'),u=ck('__CXY_UID_');"
                "if(!(t&&u)){try{var a=JSON.parse(ck('id-application'));t=a.token||t;u=a.userId||u;}catch(e){}}"
                "if(t&&u&&t.length>16&&window.wx&&window.wx.postMessage)"
                "window.wx.postMessage(JSON.stringify({command:'cx_token',token:t,uid:String(u)}));}catch(e){}"));
    }
    void on_message(wxWebViewEvent& evt)
    {
        nlohmann::json j = nlohmann::json::parse(evt.GetString().ToStdString(wxConvUTF8), nullptr, false);
        if (j.is_discarded() || !j.is_object()) return;
        const std::string cmd = j.value("command", std::string());
        if (cmd == "page_ready") {
            if (!m_ready) { m_ready = true; load_state(m_status, 1, PT("Aguardando você entrar…")); show_page(); }
            return;
        }
        if (cmd != "cx_token" || m_done) return;
        const std::string token = j.value("token", std::string()), uid = j.value("uid", std::string());
        if (token.empty() || uid.empty()) return;
        m_done = true; // the token itself is never logged
        m_timer.Stop();
        const std::string region = m_china ? "china" : "global";
        std::thread([token, uid, region] {
            const std::string err = CrealityCloud::get().login_with_token(token, uid, region);
            wxGetApp().CallAfter([err] {
                if (!err.empty() && !CrealityCloud::get().logged_in())
                    wxMessageBox(wxString::FromUTF8(err), PT("Conta Creality"), wxOK | wxICON_WARNING);
            });
        }).detach();
        EndModal(wxID_OK);
    }

    wxWebView*    m_browser{};
    wxPanel*      m_cover{};
    wxStaticText* m_cover_text{};
    wxTimer       m_timer;
    bool          m_china{false};
    bool          m_done{false};
    bool          m_ready{false};
    int           m_polls{0};
    wxStaticText* m_status{};
};
} // namespace

namespace {
class CrealitySheet : public Sheet
{
public:
    explicit CrealitySheet(wxWindow* parent)
        : Sheet(parent, PT("Entrar na conta Creality"), PT("Entrar na conta Creality"),
                PT("Use o mesmo e-mail e a mesma senha do aplicativo Creality Cloud no seu celular."),
                {PT("Veja a impressão ao vivo, de qualquer lugar, e pause, continue ou cancele."),
                 PT("~A senha vai só para a Creality. O Pelagic não a guarda: guarda apenas uma permissão de acesso, protegida neste computador.")},
                PT("Entrar"))
    {
        m_social = new pelagic_ui::Button(this, PT("Entrar com Google, Apple, Facebook ou X"), pelagic_ui::Button::Secondary);
        m_social->SetMinSize(wxSize(-1, FromDIP(40)));
        m_body->Add(m_social, 0, wxEXPAND | wxBOTTOM, 10);
        auto* orl = new wxStaticText(this, wxID_ANY, PT("ou use e-mail e senha"));
        orl->SetForegroundColour(kMist);
        m_body->Add(orl, 0, wxALIGN_CENTER_HORIZONTAL | wxBOTTOM, 12);
        m_user = add_field(PT("E-mail da conta Creality"), PT("seu-email@exemplo.com"), false);
        m_pass = add_field(PT("Senha"), PT("Digite sua senha"), true);
        m_pass_frame = m_pass->GetParent()->GetParent();
        // Plain-text twin of the password field, swapped in by "Mostrar a senha" (a password style cannot be toggled in place).
        m_plain = make_input(false, PT("Digite sua senha"), m_plain_frame);
        m_body->Add(m_plain_frame, 0, wxEXPAND | wxBOTTOM, 14);
        m_plain_frame->Hide();
        m_show = new wxCheckBox(this, wxID_ANY, PT("Mostrar a senha"));
        m_show->SetForegroundColour(kMist);
        m_body->Add(m_show, 0, wxBOTTOM, 12);
        m_show->Bind(wxEVT_CHECKBOX, [this](wxCommandEvent&) {
            const bool on = m_show->GetValue();
            if (on) m_plain->ChangeValue(m_pass->GetValue()); else m_pass->ChangeValue(m_plain->GetValue());
            m_pass_frame->Show(!on);
            m_plain_frame->Show(on);
            (on ? m_plain : m_pass)->SetFocus();
            Layout();
        });
        m_plain->Bind(wxEVT_TEXT_ENTER, [this](wxCommandEvent&) { submit(); });
        m_china = new wxCheckBox(this, wxID_ANY, PT("Minha conta é da China (creality.cn)"));
        m_china->SetForegroundColour(kMist);
        m_body->Add(m_china, 0, wxBOTTOM, 2);
        auto* hc = new wxStaticText(this, wxID_ANY, PT("Só marque se criou a conta no site chinês da Creality."));
        hc->SetForegroundColour(kMist);
        hc->Wrap(FromDIP(440));
        m_body->Add(hc, 0, wxLEFT | wxBOTTOM, 24);
        auto* hp = new wxStaticText(this, wxID_ANY, PT("Esqueceu a senha? Recupere no aplicativo Creality Cloud e volte aqui."));
        hp->SetForegroundColour(kFoam);
        hp->Wrap(FromDIP(480));
        m_body->Add(hp, 0, wxBOTTOM, 4);
        finish();
        m_social->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) {
            CrealityWebDialog web(this, m_china->GetValue());
            if (web.ShowModal() == wxID_OK) EndModal(wxID_OK);
        });
        m_go->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { submit(); });
        m_pass->Bind(wxEVT_TEXT_ENTER, [this](wxCommandEvent&) { submit(); });
        m_user->Bind(wxEVT_TEXT_ENTER, [this](wxCommandEvent&) { m_pass->SetFocus(); });
        m_user->SetFocus();
    }

private:
    void submit()
    {
        if (m_busy) return;
        const std::string a = m_user->GetValue().ToStdString(wxConvUTF8),
                          pw = (m_show->GetValue() ? m_plain : m_pass)->GetValue().ToStdString(wxConvUTF8);
        if (a.empty() || pw.empty()) {
            say(PT("Preencha o e-mail e a senha para continuar."), kWarnC);
            return;
        }
        m_busy = true;
        m_go->Enable(false);
        say(PT("Entrando… isso leva alguns segundos."), kMist);
        const std::string region = m_china->GetValue() ? "china" : "global";
        wxWeakRef<CrealitySheet> self(this);
        std::thread([self, a, pw, region] {
            const std::string err = CrealityCloud::get().login(a, pw, region);
            wxGetApp().CallAfter([self, err] {
                if (!self) return;
                self->m_busy = false;
                if (err.empty() || CrealityCloud::get().logged_in()) {
                    self->m_pass->Clear();
                    self->m_plain->Clear();
                    self->EndModal(wxID_OK);
                    return;
                }
                self->m_go->Enable(true);
                self->say(PT("Não deu para entrar. Confira o e-mail e a senha e tente de novo.\n") + wxString::FromUTF8(err), kBadC);
            });
        }).detach();
    }

    wxTextCtrl* m_user{};
    wxTextCtrl* m_pass{};
    wxTextCtrl* m_plain{};
    wxWindow *  m_pass_frame{}, *m_plain_frame{};
    wxCheckBox* m_show{};
    wxCheckBox* m_china{};
    pelagic_ui::Button* m_social{};
    bool        m_busy{false};
};
} // namespace

namespace {
// Anycubic: Anycubic's own web page inside a private web view. The page keeps its session token in localStorage
// ("XX-Token"); it is read from there once the user has signed in, then the dialog closes.
class AnycubicLoginDialog : public wxDialog
{
public:
    explicit AnycubicLoginDialog(wxWindow* parent)
        : wxDialog(parent, wxID_ANY, PT("Anycubic · página de login"), wxDefaultPosition, wxSize(760, 800), wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER), m_timer(this)
    {
        SetBackgroundColour(kAbyss);
        auto* v = new wxBoxSizer(wxVERTICAL);
        v->Add(make_steps_banner(this,
                                 {PT("Entre na sua conta Anycubic, na página abaixo."),
                                  PT("1.  Digite o e-mail (Email) e a senha (Password)."),
                                  PT("2.  Se aparecer uma caixinha de termos, marque-a. Depois clique em \"Sign In\" (Entrar)."),
                                  PT("Esta janela fecha sozinha. A página está em inglês; se ela demorar, clique em Recarregar.")},
                                 wxString::FromUTF8("\xE2\x9A\xA0 ") + PT("Se você usa o app da Anycubic no celular, talvez precise entrar nele de novo."),
                                 "cloud-universe.anycubic.com", PT("página oficial da Anycubic")),
                 0, wxEXPAND);
        const wxString url = wxString::FromUTF8("https://cloud-universe.anycubic.com/");
#ifdef __WXOSX__
        wxWebViewConfiguration cfg = wxWebView::NewConfiguration();
        cfg.EnablePersistentStorage(false); // private: never reuses an older session
        m_browser = wxWebView::New(cfg);
        if (m_browser) {
            m_browser->Create(this, wxID_ANY, url, wxDefaultPosition, wxDefaultSize, wxBORDER_NONE);
            m_browser->AddScriptMessageHandler("wx");
        }
#else
        m_browser = WebView::CreateWebView(this, url);
#endif
        if (!m_browser) {
            v->Add(new wxStaticText(this, wxID_ANY, PT("Não foi possível criar o navegador embutido.")), 1, wxALL, 20);
        } else {
            // The manufacturer's page is kept out of sight while it loads (white page, spinner, copyright line): a calm
            // Pelagic panel stands in until the form has drawn.
            m_cover = new wxPanel(this);
            m_cover->SetBackgroundColour(kAbyss);
            auto* cs = new wxBoxSizer(wxVERTICAL);
            m_cover_text = new wxStaticText(m_cover, wxID_ANY, PT("Abrindo a página da Anycubic…"), wxDefaultPosition, wxDefaultSize, wxALIGN_CENTRE_HORIZONTAL);
            m_cover_text->SetForegroundColour(kMist);
            m_cover_text->SetFont(pelagic_ui::font_of(m_cover_text, 2, false));
            cs->AddStretchSpacer();
            cs->Add(m_cover_text, 0, wxALIGN_CENTER_HORIZONTAL);
            cs->AddStretchSpacer();
            m_cover->SetSizer(cs);
            v->Add(m_cover, 1, wxEXPAND);
            v->Add(m_browser, 1, wxEXPAND);
            m_browser->Hide();
            m_browser->Bind(wxEVT_WEBVIEW_SCRIPT_MESSAGE_RECEIVED, &AnycubicLoginDialog::on_message, this);
            Bind(wxEVT_TIMER, [this](wxTimerEvent&) { poll(); });
            m_timer.Start(1500);
        }
        add_footer(this, v, m_status, PT("Carregando a página… isso pode levar alguns segundos."), [this] { m_polls = 0; if (m_browser) m_browser->Reload(); });
        if (m_browser)
            m_browser->Bind(wxEVT_WEBVIEW_ERROR, [this](wxWebViewEvent& e) {
                load_state(m_status, 2, wxEmptyString);
                if (m_cover_text) { m_cover_text->SetLabel(PT("Não foi possível abrir a página da Anycubic.")); m_cover->Layout(); }
                e.Skip();
            });
        SetSizer(v);
        CentreOnParent();
        tour_autoclose(this);
    }
    ~AnycubicLoginDialog() override { m_timer.Stop(); }

private:
    void show_page()
    {
        if (!m_cover || !m_browser) return;
        m_cover->Hide();
        m_browser->Show();
        Layout();
        m_cover = nullptr;
        m_cover_text = nullptr;
    }
    void poll()
    {
        if (++m_polls == 14 && !m_ready) { load_state(m_status, 2, wxEmptyString); show_page(); } // about 20 s without a drawn page: show it as it is
        if (m_browser && !m_done)
            m_browser->RunScriptAsync(wxString::FromUTF8(
                "try{if(document.body&&Array.prototype.some.call(document.querySelectorAll('button'),function(b){return b.innerText.trim().length>0;}))window.wx.postMessage(JSON.stringify({command:'page_ready'}));}catch(e){}"
                "try{var t=window.localStorage.getItem('XX-Token');"
                "if(t&&t.length>16&&window.wx&&window.wx.postMessage)"
                "window.wx.postMessage(JSON.stringify({command:'ac_token',token:t}));}catch(e){}"));
    }
    void on_message(wxWebViewEvent& evt)
    {
        nlohmann::json j = nlohmann::json::parse(evt.GetString().ToStdString(wxConvUTF8), nullptr, false);
        if (!j.is_discarded() && j.is_object() && j.value("command", std::string()) == "page_ready") {
            if (!m_ready) { m_ready = true; load_state(m_status, 1, PT("Aguardando você entrar…")); show_page(); }
            return;
        }
        if (j.is_discarded() || !j.is_object() || j.value("command", std::string()) != "ac_token" || m_done)
            return;
        const std::string token = j.value("token", std::string());
        if (token.empty()) return;
        m_done = true; // the token itself is never logged
        m_timer.Stop();
        std::thread([token] {
            const std::string err = AnycubicCloud::get().login_with_token(token);
            wxGetApp().CallAfter([err] {
                if (!err.empty() && !AnycubicCloud::get().logged_in())
                    wxMessageBox(wxString::FromUTF8(err), PT("Conta Anycubic"), wxOK | wxICON_WARNING);
            });
        }).detach();
        EndModal(wxID_OK);
    }

    wxWebView* m_browser{};
    wxPanel*   m_cover{};
    wxStaticText* m_cover_text{};
    wxTimer    m_timer;
    bool       m_done{false};
    bool       m_ready{false};
    int        m_polls{0};
    wxStaticText* m_status{};
};
} // namespace

void PelagicAccount::show_anycubic_login(wxWindow* parent)
{
    if (!show_intro(parent, PT("Anycubic"), PT("Vamos abrir a página oficial da Anycubic numa janela do Pelagic. Você entra lá e a janela fecha sozinha."),
                    {PT("Veja o estado das suas impressoras e use pausar, continuar e cancelar, de qualquer lugar."),
                     PT("~Recurso experimental: a Anycubic não documenta esse acesso, então o estado pode atrasar ou falhar."),
                     PT("~A senha é digitada na página da Anycubic. O Pelagic não a vê nem a guarda."),
                     PT("~A Anycubic permite um login por vez: o aplicativo do celular pode pedir para entrar de novo.")},
                    PT("Abrir o login")))
        return;
    AnycubicLoginDialog dlg(parent);
    dlg.ShowModal();
}

bool PelagicAccount::show_creality_login(wxWindow* parent)
{
    CrealitySheet dlg(parent);
    return dlg.ShowModal() == wxID_OK;
}

bool PelagicAccount::show_web_login(wxWindow* parent)
{
    if (!FlashforgePrinterAgent::plugin_available())
        return false;
    if (!show_intro(parent, PT("Flashforge"), PT("Vamos abrir a página oficial da Flashforge numa janela do Pelagic. Você entra lá e a janela fecha sozinha."),
                    {PT("Veja a câmera, as temperaturas e o andamento, e controle a impressora de qualquer lugar."),
                     PT("~A senha é digitada na página da Flashforge. O Pelagic não a vê nem a guarda."),
                     PT("~A página pode aparecer em inglês. É normal: é a página oficial da Flashforge.")}, PT("Abrir o login")))
        return false;
    WebLoginDialog dlg(parent);
    return dlg.ShowModal() == wxID_OK;
}

void PelagicAccount::tour(const std::string& what)
{
    if (what == "creality") { CrealitySheet dlg(nullptr); dlg.ShowModal(); }
    else if (what == "intro-ff") {
        show_intro(nullptr, PT("Flashforge"), PT("Vamos abrir a página oficial da Flashforge numa janela do Pelagic. Você entra lá e a janela fecha sozinha."),
                   {PT("Veja a câmera, as temperaturas e o andamento, e controle a impressora de qualquer lugar."),
                    PT("~A senha é digitada na página da Flashforge. O Pelagic não a vê nem a guarda."),
                    PT("~A página pode aparecer em inglês. É normal: é a página oficial da Flashforge.")}, PT("Abrir o login"));
    } else if (what == "web-ac") { AnycubicLoginDialog dlg(nullptr); dlg.ShowModal(); }
    else if (what == "web-ff") { WebLoginDialog dlg(nullptr); dlg.ShowModal(); }
    else if (what == "web-cx") { CrealityWebDialog dlg(nullptr, false); dlg.ShowModal(); }
}

bool PelagicAccount::show_login(wxWindow* parent)
{
    // The web sign-in already offers password, SMS and Google/Apple: open it directly.
    if (FlashforgePrinterAgent::plugin_available())
        return show_web_login(parent);
    if (!FlashforgePrinterAgent::plugin_available()) {
        wxMessageBox(PT("O plugin oficial da Flashforge não está disponível neste app:\n") + wxString::FromUTF8(FlashforgePrinterAgent::plugin_error()),
                     PT("Conta Flashforge"), wxOK | wxICON_WARNING, parent);
        return false;
    }
    LoginDialog dlg(parent);
    return dlg.ShowModal() == wxID_OK;
}

void PelagicAccount::startup(wxWindow* parent)
{
    wxWeakRef<wxWindow> p(parent);
    if (std::getenv("PELAGIC_DEMO")) // UI tour: never open the sign-in dialog
        return;
    std::thread([p]() {
        if (!FlashforgePrinterAgent::plugin_available())
            return;
        auto&       acc = FlashforgeAccount::get();
        std::string err;
        if (acc.has_saved_session())
            err = acc.restore();
        else
            err = "sem sessão";
        BOOST_LOG_TRIVIAL(info) << "PelagicAccount startup: restore " << (err.empty() ? "ok" : ("failed: " + err));
        if (err.empty())
            return;
        wxGetApp().CallAfter([p]() {
            if (!p || FlashforgeAccount::get().logged_in())
                return;
            if (auto* c = wxGetApp().app_config)
                if (c->get(kPromptKey) == "0")
                    return;
            PelagicAccount::show_login(p);
        });
    }).detach();
}

// ------------------------------------------------------------------------------------------
PelagicAccountPanel::PelagicAccountPanel(wxWindow* parent) : wxPanel(parent)
{
    SetBackgroundColour(kAbyss);
    SetForegroundColour(kFoam);
    auto* v = new wxBoxSizer(wxVERTICAL);
    m_who = new wxStaticText(this, wxID_ANY, wxEmptyString);
    auto f = m_who->GetFont();
    f.SetPointSize(f.GetPointSize() + 3);
    f.SetWeight(wxFONTWEIGHT_BOLD);
    m_who->SetFont(f);
    m_who->SetForegroundColour(kFoam);
    v->Add(m_who, 0, wxALL, 12);

    m_hint_card = pelagic_ui::make_card(this);
    m_hint = new wxStaticText(m_hint_card, wxID_ANY, PT("Entre com a sua conta Flashforge para controlar suas impressoras de qualquer lugar, sem precisar do código de acesso da rede local.\n\n"
                                                                                   "•  Veja a câmera e o andamento da impressão\n"
                                                                                   "•  Controle temperaturas, movimento e filamentos (IFS)\n"
                                                                                   "•  Pause, continue ou cancele a distância\n"
                                                                                   "•  Entrada rápida com Google, Apple ou e-mail\n\n"
                                                                                   "O controle pela rede local continua funcionando sem conta."));
    m_hint->SetForegroundColour(kMist);
    m_hint->Wrap(520);
    auto* hp = new wxBoxSizer(wxHORIZONTAL);
    hp->Add(new pelagic_ui::Illustration(m_hint_card, pelagic_ui::Illustration::AccountKind, 128), 0, wxALL | wxALIGN_CENTER_VERTICAL, 18);
    m_login = new pelagic_ui::Button(m_hint_card, PT("Entrar…"), pelagic_ui::Button::Primary);
    auto* hv = new wxBoxSizer(wxVERTICAL);
    hv->Add(m_hint, 0, wxBOTTOM, 14);
    hv->Add(m_login, 0);
    hp->Add(hv, 1, wxTOP | wxBOTTOM | wxRIGHT | wxALIGN_CENTER_VERTICAL, 18);
    m_hint_card->SetSizer(hp);
    v->Add(m_hint_card, 0, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, 12);
    auto* top = new wxBoxSizer(wxHORIZONTAL);
    m_logout = new pelagic_ui::Button(this, PT("Sair da conta"), pelagic_ui::Button::Secondary);
    m_reload = new pelagic_ui::Button(this, PT("Atualizar lista"), pelagic_ui::Button::Secondary);
    for (auto* b : {(wxWindow*)m_logout, (wxWindow*)m_reload})
        top->Add(b, 0, wxRIGHT, 8);
    v->Add(top, 0, wxLEFT | wxRIGHT, 12);

    m_hdr = new wxStaticText(this, wxID_ANY, PT("Impressoras vinculadas à conta"));
    m_hdr->SetForegroundColour(kMist);
    v->Add(m_hdr, 0, wxTOP | wxLEFT, 14);
    m_rows = new wxScrolledWindow(this);
    m_rows->SetScrollRate(0, 10);
    m_rows->SetBackgroundColour(kAbyss);
    m_rows->SetSizer(new wxBoxSizer(wxVERTICAL));
    v->Add(m_rows, 1, wxEXPAND | wxALL, 12);

    auto* bot = new wxBoxSizer(wxHORIZONTAL);
    m_bind   = new pelagic_ui::Button(this, PT("Vincular a impressora conectada"));
    m_unbind = new pelagic_ui::Button(this, PT("Desvincular selecionada"), pelagic_ui::Button::Danger);
    bot->Add(m_bind, 0, wxRIGHT, 8);
    bot->Add(m_unbind, 0);
    v->Add(bot, 0, wxLEFT | wxRIGHT, 12);

    m_note = new wxStaticText(this, wxID_ANY, wxEmptyString);
    m_note->SetForegroundColour(kMist);
    v->Add(m_note, 0, wxALL, 12);
    SetSizer(v);

    m_login->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) {
        PelagicAccount::show_login(this);
        refresh();
    });
    m_logout->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) {
        if (wxMessageBox(PT("Sair da conta Flashforge neste computador?"), PT("Conta Flashforge"), wxYES_NO | wxICON_QUESTION, this) != wxYES)
            return;
        std::thread([]() { FlashforgeAccount::get().logout(); }).detach();
    });
    m_reload->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) {
        m_note->SetLabel(PT("Atualizando…"));
        std::thread([]() { FlashforgeAccount::get().refresh_devices(); }).detach();
    });
    m_bind->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { bind_current(); });
    m_unbind->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) {
        long i = m_sel;
        auto devs = FlashforgeAccount::get().devices();
        if (i < 0 || i >= (long) devs.size())
            return;
        const auto d = devs[i];
        if (wxMessageBox(PT("Desvincular ") + wxString::FromUTF8(d.name) + PT(" da conta?"), PT("Conta Flashforge"), wxYES_NO | wxICON_QUESTION, this) != wxYES)
            return;
        wxWeakRef<PelagicAccountPanel> self(this);
        std::thread([self, d]() {
            std::string err = FlashforgeAccount::get().unbind_device(d.id);
            wxGetApp().CallAfter([self, err]() { if (self) self->m_note->SetLabel(err.empty() ? PT("Impressora desvinculada.") : wxString::FromUTF8(err)); });
        }).detach();
    });

    wxWeakRef<PelagicAccountPanel> self(this);
    FlashforgeAccount::get().set_on_change([self]() { wxGetApp().CallAfter([self]() { if (self) self->refresh(); }); });
    refresh();
}

PelagicAccountPanel::~PelagicAccountPanel() { FlashforgeAccount::get().set_on_change(nullptr); }

void PelagicAccountPanel::refresh()
{
    auto& acc = FlashforgeAccount::get();
    const bool in = acc.logged_in();
    if (in) {
        auto p = acc.profile();
        wxString name = wxString::FromUTF8(p.nickname.empty() ? p.email : p.nickname);
        m_who->SetLabel(PT("Conectado como ") + name);
    } else {
        m_who->SetLabel(PT("Conta Flashforge (opcional)"));
    }
    m_login->Show(!in);
    m_logout->Show(in);
    m_reload->Show(in);
    m_bind->Show(in);
    m_unbind->Show(in);
    m_hdr->Show(in);
    m_rows->Show(in);
    m_hint_card->Show(!in);
    Layout();
    m_rows->DestroyChildren();
    m_sel = -1;
    if (in) {
        auto*       rs   = m_rows->GetSizer();
        const auto  devs = acc.devices();
        for (size_t idx = 0; idx < devs.size(); ++idx) {
            const auto& d    = devs[idx];
            auto*       card = pelagic_ui::make_card(m_rows);
            auto*       h    = new wxBoxSizer(wxHORIZONTAL);
            auto*       txt  = new wxBoxSizer(wxVERTICAL);
            auto*       nm   = new wxStaticText(card, wxID_ANY, wxString::FromUTF8(d.name));
            nm->SetFont(pelagic_ui::font_of(nm, 2, true));
            nm->SetForegroundColour(kFoam);
            auto* sub = new wxStaticText(card, wxID_ANY, wxString::FromUTF8(d.model) + wxString::FromUTF8("  \xC2\xB7  ") + PT("Série ") + wxString::FromUTF8(d.serial));
            sub->SetForegroundColour(kMist);
            txt->Add(nm, 0, wxBOTTOM, 2);
            txt->Add(sub, 0);
            auto* pill = new pelagic_ui::Pill(card);
            pill->Set(state_pt(d.status), wxColour(0x5B, 0xE6, 0xD6));
            h->Add(txt, 1, wxALL | wxALIGN_CENTER_VERTICAL, 14);
            h->Add(pill, 0, wxRIGHT | wxALIGN_CENTER_VERTICAL, 14);
            card->SetSizer(h);
            auto select = [this, idx](wxMouseEvent&) {
                m_sel = (int) idx;
                for (size_t k = 0; k < m_rows->GetChildren().GetCount(); ++k) {
                    auto* w = m_rows->GetChildren()[k];
                    w->SetBackgroundColour((int) k == m_sel ? wxColour(0x12, 0x3A, 0x4A) : pelagic_ui::kCard);
                    w->Refresh();
                }
            };
            for (wxWindow* w : {(wxWindow*) card, (wxWindow*) nm, (wxWindow*) sub})
                w->Bind(wxEVT_LEFT_DOWN, select);
            rs->Add(card, 0, wxEXPAND | wxBOTTOM, 8);
        }
        m_rows->GetSizer()->Layout();
        m_rows->FitInside();
        if (m_note->GetLabel().empty() || m_note->GetLabel() == PT("Atualizando…"))
            m_note->SetLabel(PT("A conta serve para vincular impressoras e usar recursos da nuvem; no modo rede local o código de acesso continua sendo da impressora."));
    }
    Layout();
}

void PelagicAccountPanel::bind_current()
{
    auto* na = wxGetApp().getAgent();
    auto  ag = na ? std::dynamic_pointer_cast<FlashforgePrinterAgent>(na->get_printer_agent()) : nullptr;
    if (!ag || !ag->is_connected()) {
        m_note->SetLabel(PT("Conecte uma impressora Flashforge na aba Device antes de vinculá-la."));
        return;
    }
    const auto        st     = ag->status();
    const std::string serial = ag->serial();
    const std::string ip     = st.ip, name = st.name;
    const unsigned short pid = (unsigned short) st.pid;
    m_note->SetLabel(PT("Vinculando…"));
    wxWeakRef<PelagicAccountPanel> self(this);
    std::thread([self, ip, serial, name, pid]() {
        std::string err = FlashforgeAccount::get().bind_lan_device(ip, 8898, serial, pid, name);
        wxGetApp().CallAfter([self, err]() { if (self) self->m_note->SetLabel(err.empty() ? PT("Impressora vinculada à conta.") : wxString::FromUTF8(err)); });
    }).detach();
}

}} // namespace Slic3r::GUI
