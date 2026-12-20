#ifndef __PELAGIC_UI_HPP__
#define __PELAGIC_UI_HPP__

// Pelagic: small owner-drawn widgets (flat buttons, progress bar, status pill, side navigation, cards) so the
// machine panel looks the same on every platform instead of using the native controls.

#include <wx/control.h>
#include <wx/panel.h>
#include <wx/colour.h>
#include <vector>

namespace Slic3r { namespace GUI { namespace pelagic_ui {

// Palette (pelagic/branding/BRAND.md)
extern const wxColour kAbyss, kDeep, kCard, kCardEdge, kCyan, kOcean, kFoam, kMist, kTide, kWarn, kDanger, kOk;

class Button : public wxControl
{
public:
    enum Kind { Primary, Secondary, Danger, Ghost };
    Button(wxWindow* parent, const wxString& label, Kind kind = Secondary);
    bool Enable(bool enable = true) override;
    void SetLabel(const wxString& label) override;

protected:
    wxSize DoGetBestSize() const override;

private:
    void on_paint(wxPaintEvent&);
    Kind m_kind;
    bool m_hover{false}, m_down{false};
};

class Bar : public wxControl
{
public:
    explicit Bar(wxWindow* parent);
    void SetValue(int percent);
    int  GetValue() const { return m_value; }

protected:
    wxSize DoGetBestSize() const override;

private:
    int m_value{0};
};

// Rounded status label with a coloured dot.
class Pill : public wxControl
{
public:
    explicit Pill(wxWindow* parent);
    void Set(const wxString& text, const wxColour& colour);

protected:
    wxSize DoGetBestSize() const override;

private:
    wxString m_text;
    wxColour m_colour;
};

// Vertical navigation list. Emits wxEVT_LISTBOX with GetInt() = selected index.
class Nav : public wxControl
{
public:
    explicit Nav(wxWindow* parent);
    void Add(const wxString& label);
    void Select(int index, bool notify = true);
    int  Selection() const { return m_sel; }

protected:
    wxSize DoGetBestSize() const override;

private:
    int  hit(const wxPoint& p) const;
    std::vector<wxString> m_items;
    int m_sel{0}, m_hover{-1};
};

// Panel with a rounded border and the card background; children should use kCard as background.
wxPanel* make_card(wxWindow* parent);

wxFont font_of(wxWindow* w, int delta_pt, bool bold);

}}} // namespace Slic3r::GUI::pelagic_ui

#endif
