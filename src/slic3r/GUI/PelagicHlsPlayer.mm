#include "PelagicHlsPlayer.hpp"

#import <AVFoundation/AVFoundation.h>
#import <AppKit/AppKit.h>
#include <wx/window.h>

namespace Slic3r { namespace GUI {

namespace {
class MacPlayer : public PelagicHlsPlayer
{
public:
    explicit MacPlayer(wxWindow* host) : m_host(host)
    {
        NSView* parent = (NSView*) host->GetHandle();
        m_view = [[NSView alloc] initWithFrame:parent.bounds];
        m_view.wantsLayer = YES;
        m_view.autoresizingMask = NSViewWidthSizable | NSViewHeightSizable;
        m_view.layer.backgroundColor = [[NSColor blackColor] CGColor];
        m_layer = [[AVPlayerLayer alloc] init];
        m_layer.videoGravity = AVLayerVideoGravityResizeAspect;
        m_layer.frame = m_view.bounds;
        m_layer.autoresizingMask = kCALayerWidthSizable | kCALayerHeightSizable;
        [m_view.layer addSublayer:m_layer];
        m_view.hidden = YES; // shown only while a stream plays, so the host paints its placeholder
        [parent addSubview:m_view];
    }
    ~MacPlayer() override
    {
        stop();
        [m_view removeFromSuperview];
        [m_layer release];
        [m_view release];
    }

    void play(const std::string& url) override
    {
        stop();
        NSURL* u = [NSURL URLWithString:[NSString stringWithUTF8String:url.c_str()]];
        if (!u)
            return;
        m_item   = [[AVPlayerItem alloc] initWithURL:u];
        m_player = [[AVPlayer alloc] initWithPlayerItem:m_item];
        m_player.muted = YES;
        m_layer.player = m_player;
        [m_player play];
        m_view.hidden = NO;
        m_last_time = -1;
    }
    void stop() override
    {
        m_view.hidden = YES;
        if (m_player) {
            [m_player pause];
            m_layer.player = nil;
            [m_player release];
            m_player = nil;
        }
        if (m_item) {
            [m_item release];
            m_item = nil;
        }
    }
    void resize() override
    {
        NSView* parent = (NSView*) m_host->GetHandle();
        m_view.frame   = parent.bounds;
        m_layer.frame  = m_view.bounds;
    }
    bool is_playing() const override
    {
        if (!m_item || m_item.status != AVPlayerItemStatusReadyToPlay)
            return false;
        const double t = CMTimeGetSeconds(m_item.currentTime);
        const bool adv = t > m_last_time + 0.05;
        m_last_time = t;
        return adv || m_player.timeControlStatus == AVPlayerTimeControlStatusPlaying;
    }
    bool failed() const override { return m_item && m_item.status == AVPlayerItemStatusFailed; }
    std::string describe() const override
    {
        if (!m_item)
            return "idle";
        std::string s = "status=" + std::to_string((int) m_item.status) + " control=" + std::to_string(m_player ? (int) m_player.timeControlStatus : -1) +
                        " t=" + std::to_string(CMTimeGetSeconds(m_item.currentTime));
        const CGSize sz = m_item.presentationSize;
        s += " size=" + std::to_string((int) sz.width) + "x" + std::to_string((int) sz.height);
        if (m_item.error)
            s += std::string(" error=") + [[m_item.error localizedDescription] UTF8String];
        return s;
    }

private:
    wxWindow*      m_host;
    NSView*        m_view{nil};
    AVPlayerLayer* m_layer{nil};
    AVPlayer*      m_player{nil};
    AVPlayerItem*  m_item{nil};
    mutable double m_last_time{-1};
};
} // namespace

bool PelagicHlsPlayer::supported() { return true; }
std::unique_ptr<PelagicHlsPlayer> PelagicHlsPlayer::create(wxWindow* host) { return std::make_unique<MacPlayer>(host); }

}} // namespace Slic3r::GUI
