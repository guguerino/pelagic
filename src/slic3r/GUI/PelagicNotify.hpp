#ifndef __PELAGIC_NOTIFY_HPP__
#define __PELAGIC_NOTIFY_HPP__

// Pelagic: desktop notifications when a print started on any brand's printer ends, fails or the printer drops offline.
// Works from the brand account caches (Flashforge, Creality, Anycubic), so it needs no open window and no Device tab.
// Switch: app config "pelagic_notify" ("0" turns it off; default on).

#include <string>
#include <vector>

namespace Slic3r { namespace GUI {

// One finished (or failed / stopped / lost) print that Pelagic watched.
struct PrintHistoryItem
{
    long long   when = 0; // unix time
    std::string brand, printer, file, result; // result: "ok", "failed", "stopped", "offline", "idle"
};

class PelagicNotify
{
public:
    // Most recent first. Kept in <data dir>/pelagic_print_history.json (last 200).
    static std::vector<PrintHistoryItem> history();
    static unsigned                      history_version(); // changes whenever history() does
    static void                          clear_history();

    // Reopens the saved Creality / Anycubic sessions once (in the background); safe to call from anywhere, any number of times.
    static void restore_sessions_once();
    // Starts watching (idempotent). Needs the wx app to be running.
    static void start();
    static bool enabled();
    static void set_enabled(bool on);
};

}} // namespace Slic3r::GUI

#endif
