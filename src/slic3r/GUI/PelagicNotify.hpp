#ifndef __PELAGIC_NOTIFY_HPP__
#define __PELAGIC_NOTIFY_HPP__

// Pelagic: desktop notifications when a print started on any brand's printer ends, fails or the printer drops offline.
// Works from the brand account caches (Flashforge, Creality, Anycubic), so it needs no open window and no Device tab.
// Switch: app config "pelagic_notify" ("0" turns it off; default on).

namespace Slic3r { namespace GUI {

class PelagicNotify
{
public:
    // Reopens the saved Creality / Anycubic sessions once (in the background); safe to call from anywhere, any number of times.
    static void restore_sessions_once();
    // Starts watching (idempotent). Needs the wx app to be running.
    static void start();
    static bool enabled();
    static void set_enabled(bool on);
};

}} // namespace Slic3r::GUI

#endif
