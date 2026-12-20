#include "PelagicCamera.hpp"
#include "PelagicHlsPlayer.hpp"
#include "slic3r/Utils/FlashforgePrinterAgent.hpp"

#include <wx/sizer.h>
#include <wx/uri.h>
#include <boost/log/trivial.hpp>
#include <chrono>

namespace Slic3r { namespace GUI {

#ifndef __APPLE__
bool PelagicHlsPlayer::supported() { return false; }
std::unique_ptr<PelagicHlsPlayer> PelagicHlsPlayer::create(wxWindow*) { return nullptr; }
#endif

namespace {
long long now_ms() { return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count(); }
// scheme://host:port/path, without query or credentials (the address can carry a token)
std::string redact(const std::string& url)
{
    wxURI u(wxString::FromUTF8(url));
    std::string s = u.GetScheme().ToStdString() + "://" + u.GetServer().ToStdString();
    if (u.HasPort())
        s += ":" + u.GetPort().ToStdString();
    s += u.GetPath().ToStdString();
    return s;
}
} // namespace

PelagicCameraPanel::PelagicCameraPanel(wxWindow* parent) : wxPanel(parent)
{
    SetBackgroundColour(wxColour(0x04, 0x14, 0x1D));
    auto* v = new wxBoxSizer(wxVERTICAL);
    m_surface = new wxPanel(this);
    m_surface->SetBackgroundColour(*wxBLACK);
    m_surface->SetMinSize(wxSize(480, 270));
    v->Add(m_surface, 1, wxEXPAND);
    m_msg = new wxStaticText(this, wxID_ANY, wxString::FromUTF8("Câmera desligada"));
    m_msg->SetForegroundColour(wxColour(0x9F, 0xD9, 0xD3));
    v->Add(m_msg, 0, wxALL, 8);
    SetSizer(v);
    if (PelagicHlsPlayer::supported()) {
        m_player = PelagicHlsPlayer::create(m_surface);
        m_surface->Bind(wxEVT_SIZE, [this](wxSizeEvent& e) {
            if (m_player)
                m_player->resize();
            e.Skip();
        });
    }
}

PelagicCameraPanel::~PelagicCameraPanel()
{
    m_player.reset();
}

void PelagicCameraPanel::start(const std::string& url)
{
    BOOST_LOG_TRIVIAL(info) << "PelagicCamera: playing " << redact(url);
    m_url = url;
    if (m_player)
        m_player->play(url);
    m_playing    = true;
    m_started_ms = now_ms();
}

void PelagicCameraPanel::stop()
{
    if (m_playing) {
        if (m_player)
            m_player->stop();
        m_playing = false;
        m_url.clear();
    }
}

void PelagicCameraPanel::update(const FlashforgeStatus& st, const std::shared_ptr<FlashforgePrinterAgent>& agent, bool connected)
{
    const bool visible = IsShownOnScreen();
    if (!connected || !visible) {
        stop();
        m_msg->SetLabel(connected ? wxString::FromUTF8("") : wxString::FromUTF8("Conecte uma impressora para ver a câmera"));
        return;
    }
    if (!m_player) {
        m_msg->SetLabel(wxString::FromUTF8("Câmera ainda não suportada neste sistema."));
        return;
    }
    if (st.camera_url.empty()) {
        stop();
        m_msg->SetLabel(wxString::FromUTF8("Esta impressora não informou endereço de câmera (ou ela está desligada)."));
        // some models only publish the address after the stream is requested
        static long long last = 0;
        if (agent && now_ms() - last > 8000) {
            last = now_ms();
            agent->post_task([agent] { agent->camera_stream(true); });
        }
        return;
    }
    if (!m_playing || m_url != st.camera_url) {
        if (agent)
            agent->post_task([agent] { agent->camera_stream(true); });
        start(st.camera_url);
        m_msg->SetLabel(wxString::FromUTF8("Conectando à câmera…"));
        return;
    }
    if (m_player->is_playing()) {
        m_msg->SetLabel(wxString::FromUTF8("Ao vivo (transmissão da nuvem Flashforge)"));
    } else {
        m_msg->SetLabel(wxString::FromUTF8("Conectando à câmera… (pode levar até 15 s)"));
        if (m_player->failed() || now_ms() - m_started_ms > 35000) { // no picture: start over
            BOOST_LOG_TRIVIAL(info) << "PelagicCamera: restarting (" << m_player->describe() << ")";
            if (agent)
                agent->post_task([agent] { agent->camera_stream(true); });
            start(st.camera_url);
        }
    }
    if (now_ms() - m_last_probe_ms > 10000) {
        m_last_probe_ms = now_ms();
        BOOST_LOG_TRIVIAL(info) << "PelagicCamera: player " << m_player->describe();
    }
}

}} // namespace Slic3r::GUI
