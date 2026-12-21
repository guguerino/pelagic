#include <cstdlib>
#include "PelagicAccount.hpp"
#include "GUI_App.hpp"
#include "slic3r/Utils/FlashforgeAccount.hpp"
#include "slic3r/Utils/AnycubicCloud.hpp"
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

// ------------------------------------------------------------------------------------------
// Web login: the page Flash Studio shows for "Login/Register" (it hosts the Google/Apple/... buttons).
// The page hands the tokens to the app through the "wx" script handler: {"command":"homepage_get_token",
// "data":{"access_token","refresh_token","expires_in","start_time"}}. Tokens are never logged.
// ------------------------------------------------------------------------------------------
class WebLoginDialog : public wxDialog
{
public:
    explicit WebLoginDialog(wxWindow* parent)
        : wxDialog(parent, wxID_ANY, PT("Entrar na conta Flashforge (web)"), wxDefaultPosition, wxSize(560, 760), wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER)
    {
        auto* v = new wxBoxSizer(wxVERTICAL);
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
        m_status = new wxStaticText(this, wxID_ANY, PT("Clique em \"Login/Register\" e escolha Google, Apple ou outro método."));
        v->Add(m_status, 0, wxALL, 8);
        SetSizer(v);
        CentreOnParent();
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
            // Inside the desktop app the page waits for the host to say where the user is; without an answer it assumes
            // China (phone login only, no Google/Apple/Facebook). Answer like the official client does for a non-China user.
            "var k=0;var r=setInterval(function(){k++;try{window.postMessage({command:'set_user_region',region:'EN'},'*');}catch(e){}if(k>=6)clearInterval(r);},700);"
            "return;}"
            "if(n>40)clearInterval(t);},500);})()"));
    }

    void on_message(wxWebViewEvent& evt)
    {
        std::string msg = evt.GetString().ToStdString(wxConvUTF8);
        nlohmann::json j = nlohmann::json::parse(msg, nullptr, false);
        if (j.is_discarded() || !j.is_object())
            return;
        const std::string cmd = j.value("command", std::string());
        BOOST_LOG_TRIVIAL(info) << "PelagicAccount web login: command=" << cmd; // never the payload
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
        m_status->SetLabel(PT("Conta verificada. Conectando…"));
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
// Anycubic: Anycubic's own web page inside a private web view. The page keeps its session token in localStorage
// ("XX-Token"); it is read from there once the user has signed in, then the dialog closes.
class AnycubicLoginDialog : public wxDialog
{
public:
    explicit AnycubicLoginDialog(wxWindow* parent)
        : wxDialog(parent, wxID_ANY, PT("Entrar na conta Anycubic"), wxDefaultPosition, wxSize(560, 760), wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER), m_timer(this)
    {
        auto* v = new wxBoxSizer(wxVERTICAL);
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
            v->Add(m_browser, 1, wxEXPAND);
            m_browser->Bind(wxEVT_WEBVIEW_SCRIPT_MESSAGE_RECEIVED, &AnycubicLoginDialog::on_message, this);
            Bind(wxEVT_TIMER, [this](wxTimerEvent&) { poll(); });
            m_timer.Start(1500);
        }
        v->Add(new wxStaticText(this, wxID_ANY, PT("Entre normalmente na Anycubic. Entrar aqui pode desconectar o app da Anycubic.")), 0, wxALL, 8);
        SetSizer(v);
        CentreOnParent();
    }
    ~AnycubicLoginDialog() override { m_timer.Stop(); }

private:
    void poll()
    {
        if (m_browser && !m_done)
            m_browser->RunScriptAsync(wxString::FromUTF8(
                "try{var t=window.localStorage.getItem('XX-Token');"
                "if(t&&t.length>16&&window.wx&&window.wx.postMessage)"
                "window.wx.postMessage(JSON.stringify({command:'ac_token',token:t}));}catch(e){}"));
    }
    void on_message(wxWebViewEvent& evt)
    {
        nlohmann::json j = nlohmann::json::parse(evt.GetString().ToStdString(wxConvUTF8), nullptr, false);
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
    wxTimer    m_timer;
    bool       m_done{false};
};
} // namespace

void PelagicAccount::show_anycubic_login(wxWindow* parent)
{
    AnycubicLoginDialog dlg(parent);
    dlg.ShowModal();
}

bool PelagicAccount::show_web_login(wxWindow* parent)
{
    if (!FlashforgePrinterAgent::plugin_available())
        return false;
    WebLoginDialog dlg(parent);
    return dlg.ShowModal() == wxID_OK;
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
