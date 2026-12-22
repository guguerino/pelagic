#ifndef __PELAGIC_UI_HPP__
#define __PELAGIC_UI_HPP__

// Pelagic: small owner-drawn widgets (flat buttons, progress bar, status pill, side navigation, cards) so the
// machine panel looks the same on every platform instead of using the native controls.

#include <wx/control.h>
#include <wx/panel.h>
#include <wx/colour.h>
#include <vector>

namespace Slic3r { namespace GUI { namespace pelagic_ui {

// true when this binary runs from "Pelagic Test.app" (test channel: red palette, "TESTE" in the title). The stable app is "Pelagic.app".
bool is_test_channel();

// Palette (pelagic/branding/BRAND.md); the test channel gets a red variant of it at start-up

extern const wxColour kAbyss, kDeep, kCard, kCardEdge, kCyan, kOcean, kFoam, kMist, kTide, kWarn, kDanger, kOk;

class Button : public wxControl
{
public:
    enum Kind { Primary, Secondary, Danger, Ghost };
    Button(wxWindow* parent, const wxString& label, Kind kind = Secondary);
    bool Enable(bool enable = true) override;
    void SetLabel(const wxString& label) override;
    void SetKind(Kind k) { m_kind = k; Refresh(); }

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
    void Clear() { m_items.clear(); m_sel = 0; m_hover = -1; InvalidateBestSize(); Refresh(); }
    void Select(int index, bool notify = true);
    int  Selection() const { return m_sel; }

protected:
    wxSize DoGetBestSize() const override;

private:
    int  hit(const wxPoint& p) const;
    std::vector<wxString> m_items;
    int m_sel{0}, m_hover{-1};
};

// Horizontal slider (emits wxEVT_SLIDER).
class Slider : public wxControl
{
public:
    Slider(wxWindow* parent, int value, int lo, int hi);
    int  GetValue() const { return m_value; }
    void SetValue(int v);

protected:
    wxSize DoGetBestSize() const override { return wxSize(FromDIP(260), FromDIP(28)); }

private:
    void set_from_x(int x);
    int  m_lo, m_hi, m_value;
    bool m_drag{false};
};

// Switch with a label (emits wxEVT_CHECKBOX).
class Toggle : public wxControl
{
public:
    Toggle(wxWindow* parent, const wxString& label);
    bool GetValue() const { return m_on; }
    void SetValue(bool v) { m_on = v; Refresh(); }

protected:
    wxSize DoGetBestSize() const override;

private:
    bool m_on{false}, m_hover{false};
};

// Numeric stepper: [-] value [+] (emits wxEVT_SPINCTRLDOUBLE).
class Stepper : public wxControl
{
public:
    Stepper(wxWindow* parent, double lo, double hi, double val, double inc, int digits = 0, const wxString& unit = wxEmptyString);
    double GetValue() const { return m_value; }
    void   SetValue(double v);
    void   SetRange(double lo, double hi);

protected:
    wxSize DoGetBestSize() const override { return wxSize(FromDIP(148), FromDIP(34)); }

private:
    void   step(int dir);
    double m_lo, m_hi, m_value, m_inc;
    int    m_digits;
    wxString m_unit;
    int    m_hover{0}; // -1 minus, +1 plus
};

// Small vector illustration for empty states (printer, cloud, camera, folder, account, search), drawn in the palette.
class Illustration : public wxControl
{
public:
    enum Kind { PrinterKind, CloudKind, CameraKind, FolderKind, AccountKind, SearchKind };
    Illustration(wxWindow* parent, Kind kind, int size_dip = 120);
    void SetKind(Kind k) { m_kind = k; Refresh(); }

private:
    Kind m_kind;
};

// Panel with a rounded border and the card background; children should use kCard as background.
wxPanel* make_card(wxWindow* parent);

wxFont font_of(wxWindow* w, int delta_pt, bool bold);

}}} // namespace Slic3r::GUI::pelagic_ui

#endif
