#ifndef __PELAGIC_HLS_PLAYER_HPP__
#define __PELAGIC_HLS_PLAYER_HPP__

// Pelagic: native HLS player (macOS: AVPlayer inside a layer of the host window's NSView).
// The bundled ffmpeg has no HLS/mpegts demuxer and WKWebView's <video> fails to decode this stream.

#include <memory>
#include <string>

class wxWindow;

namespace Slic3r { namespace GUI {

class PelagicHlsPlayer
{
public:
    static bool supported();
    static std::unique_ptr<PelagicHlsPlayer> create(wxWindow* host);
    virtual ~PelagicHlsPlayer() = default;

    virtual void        play(const std::string& url) = 0;
    virtual void        stop() = 0;
    virtual void        resize() = 0;                 // call when the host window changes size
    virtual bool        is_playing() const = 0;       // frames are actually advancing
    virtual bool        failed() const = 0;
    virtual std::string describe() const = 0;         // short state text for the log
};

}} // namespace Slic3r::GUI

#endif
