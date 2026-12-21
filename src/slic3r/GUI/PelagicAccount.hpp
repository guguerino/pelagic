#ifndef __PELAGIC_ACCOUNT_HPP__
#define __PELAGIC_ACCOUNT_HPP__

// Pelagic: Flashforge account UI (login dialog, "Conta" tab, startup prompt), like Flash Studio's login.
// The credentials are typed by the user and handed straight to the official plugin; see FlashforgeAccount.

#include <string>
#include <wx/panel.h>
#include "PelagicUi.hpp"

class wxButton;
class wxListCtrl;
class wxStaticText;

namespace Slic3r { namespace GUI {

class PelagicAccount
{
public:
    // Blocking-free: shows the login dialog modally. Returns true when the user logged in.
    static bool show_login(wxWindow* parent);
    // Login through the Flashforge web page (Google, Apple, ...), the same one Flash Studio uses.
    static bool show_web_login(wxWindow* parent);
    // Anycubic: the user signs in on Anycubic's own page; Pelagic only reads the session token the page keeps.
    static void show_anycubic_login(wxWindow* parent);
    // Creality: e-mail and password go only to Creality's servers; the dialog signs in and closes when it works. True on success.
    static bool show_creality_login(wxWindow* parent);
    // Development aid (UI tour): shows one of the sign-in sheets so it can be captured. what = creality | intro-ff | web-ff | web-ac.
    static void tour(const std::string& what);
    // At startup: restores the saved session; if there is none (or it expired) asks the user to log in.
    static void startup(wxWindow* parent);
};

class PelagicAccountPanel : public wxPanel
{
public:
    explicit PelagicAccountPanel(wxWindow* parent);
    ~PelagicAccountPanel() override;

private:
    void refresh();
    void bind_current();

    wxStaticText* m_who{};
    wxStaticText* m_note{};
    wxScrolledWindow* m_rows{};
    int               m_sel{-1};
    pelagic_ui::Button *m_login{}, *m_logout{}, *m_reload{}, *m_bind{}, *m_unbind{};
    wxStaticText*       m_hdr{};
    wxStaticText*       m_hint{};
    wxWindow*           m_hint_card{};
};

}} // namespace Slic3r::GUI

#endif
