#ifndef __PELAGIC_CAMERA_HPP__
#define __PELAGIC_CAMERA_HPP__

// Pelagic: live camera of a Flashforge printer. The stream address comes from the printer's detail
// (cameraStreamUrl): an HLS (.m3u8) playlist played by PelagicHlsPlayer.

#include <wx/panel.h>
#include <wx/stattext.h>
#include <memory>
#include <string>

namespace Slic3r {
class FlashforgePrinterAgent;
struct FlashforgeStatus;
namespace GUI {

class PelagicHlsPlayer;

class PelagicCameraPanel : public wxPanel
{
public:
    explicit PelagicCameraPanel(wxWindow* parent);
    ~PelagicCameraPanel() override;

    // Called about once a second by the owner. Starts/stops playback by itself: the stream only runs while
    // this panel is on screen.
    void update(const FlashforgeStatus& st, const std::shared_ptr<FlashforgePrinterAgent>& agent, bool connected);

private:
    void start(const std::string& url);
    void stop();

    wxPanel*                          m_surface{};
    std::unique_ptr<PelagicHlsPlayer> m_player;
    wxStaticText*                     m_msg{};
    std::string                       m_url;
    bool                              m_playing{false};
    long long                         m_started_ms{0};
    long long                         m_last_probe_ms{0};
};

}} // namespace Slic3r::GUI

#endif
