#ifndef __PELAGIC_CATALOG_HPP__
#define __PELAGIC_CATALOG_HPP__

// Pelagic: catalogue of the printers Pelagic knows (read from the bundled vendor profiles), grouped by brand and
// sorted newest first, plus the card widget and the detail dialog the Device tab uses to present them.

#include <wx/control.h>
#include <wx/panel.h>
#include <wx/image.h>
#include <wx/bitmap.h>
#include <wx/colour.h>
#include <wx/string.h>
#include <string>
#include <vector>

namespace Slic3r { namespace GUI { namespace pelagic_ui {

struct ModelInfo
{
    std::string vendor;       // profile vendor id ("BBL", "Creality"…)
    std::string brand;        // display name ("Bambu Lab", "Creality"…)
    std::string name;         // "Creality K1"
    std::string short_name;   // "K1"
    int         release = 0;  // yyyymm, 0 = unknown
    std::string cover;        // absolute path of the cover picture, may be empty
    bool        cloud = false, lan = false, camera = false;
    std::string connection_note;
    // filled by load_details()
    bool        details_loaded = false;
    double      bed_x = 0, bed_y = 0, bed_z = 0;
    std::string nozzles;
};

struct BrandInfo
{
    std::string            vendor, name;
    bool                   featured = false;
    bool                   cloud = false, lan = false;
    std::vector<ModelInfo> models; // newest first
    std::string            cloud_note;
};

// Every vendor of resources/profiles, featured brands (Flashforge, Bambu Lab, Creality, Anycubic) first.
const std::vector<BrandInfo>& catalog();
const BrandInfo*              find_brand(const std::string& vendor);
// Best matching model for a free text ("Creator 5", "Flashforge Adventurer 5M Pro"…), may be nullptr.
const ModelInfo*              guess_model(const std::string& text, const std::string& vendor_hint = std::string());
void                          load_details(ModelInfo& m);
wxString                      release_text(const ModelInfo& m);
wxImage                       load_cover(const std::string& path, int size);

struct Badge
{
    wxString text;
    wxColour colour;
};

// Clickable card: picture on top, title, subtitle, badges. Sends wxEVT_BUTTON when clicked; a click on the small
// "i" sends wxEVT_MENU (details).
class Tile : public wxControl
{
public:
    Tile(wxWindow* parent, const wxSize& size);
    void set(const wxString& title, const wxString& subtitle, const wxImage& image, const std::vector<Badge>& badges,
             const Badge& status = Badge(), bool info_button = true);
    void SetSelected(bool s) { m_selected = s; Refresh(); }

private:
    wxString           m_title, m_sub;
    wxImage            m_img;
    wxBitmap           m_bmp;
    std::vector<Badge> m_badges;
    Badge              m_status;
    bool               m_info{true}, m_hover{false}, m_selected{false}, m_info_hover{false};
    wxRect             info_rect() const;
};

// Wrapping grid of fixed-size children (tiles). Lays itself out on size and reports its height to the parent,
// which wxWrapSizer does not do reliably inside scrolled windows.
class Flow : public wxPanel
{
public:
    explicit Flow(wxWindow* parent, int gap_dip = 14);
    void Clear();            // destroys the children
    void Relayout();
protected:
    wxSize DoGetBestSize() const override; // one column's width: the children wrap, so they must not widen the page
private:
    int m_gap;
    int m_h{0};
};

struct DetailRow
{
    wxString label, value;
};

struct ConnRow
{
    wxString label, state;
    int      level = 0; // 2 available, 1 partial / needs setup, 0 not available
};

// Modal with the picture, badges, spec tiles and the remote-control status; returns wxID_OK when the primary button was used.
int show_details(wxWindow* parent, const wxString& title, const wxString& subtitle, const wxImage& image, const std::vector<Badge>& badges,
                 const std::vector<DetailRow>& specs, const std::vector<ConnRow>& conns, const wxString& note, const wxString& primary_label);

}}} // namespace Slic3r::GUI::pelagic_ui

#endif
