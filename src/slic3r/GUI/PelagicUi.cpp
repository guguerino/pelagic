#include "PelagicUi.hpp"

#include <wx/dcbuffer.h>
#include <wx/graphics.h>
#include <wx/dcclient.h>
#include <wx/event.h>
#include <algorithm>
#include <cmath>
#include <memory>
#include <wx/spinctrl.h>
#ifdef __APPLE__
#include <mach-o/dyld.h>
#endif
#include <cstdlib>
#include <string>

namespace Slic3r { namespace GUI { namespace pelagic_ui {

bool is_test_channel()
{
    static const bool test = [] {
#ifdef __APPLE__
        char buf[4096];
        uint32_t n = sizeof(buf);
        if (_NSGetExecutablePath(buf, &n) == 0 && std::string(buf).find("Pelagic Test.app") != std::string::npos) return true;
#endif
        return std::getenv("PELAGIC_TEST_CHANNEL") != nullptr;
    }();
    return test;
}

namespace {
// stable = blue/teal "Pelagic" palette; test channel = same roles in red so the two can never be confused
wxColour pick(const wxColour& stable, const wxColour& test) { return is_test_channel() ? test : stable; }
} // namespace

const wxColour kAbyss = pick(wxColour(0x04, 0x14, 0x1D), wxColour(0x1D, 0x07, 0x08)), kDeep = pick(wxColour(0x0B, 0x3B, 0x4D), wxColour(0x4D, 0x12, 0x0B)),
               kCard = pick(wxColour(0x0A, 0x22, 0x2E), wxColour(0x2E, 0x10, 0x10)), kCardEdge = pick(wxColour(0x14, 0x3C, 0x4B), wxColour(0x4B, 0x1A, 0x14)),
               kCyan = pick(wxColour(0x5B, 0xE6, 0xD6), wxColour(0xFF, 0x6A, 0x5C)), kOcean = pick(wxColour(0x0F, 0x9B, 0xB0), wxColour(0xD1, 0x3B, 0x30)),
               kFoam = pick(wxColour(0xF2, 0xFF, 0xFD), wxColour(0xFF, 0xF2, 0xF0)), kMist = pick(wxColour(0x9F, 0xD9, 0xD3), wxColour(0xD9, 0xA3, 0x9F)),
               kTide = pick(wxColour(0x84, 0xB4, 0xBA), wxColour(0xBA, 0x88, 0x84)), kWarn(0xF5, 0xB9, 0x4A), kDanger(0xFF, 0x6B, 0x6B), kOk(0x6B, 0xE5, 0x9B);

wxFont font_of(wxWindow* w, int delta_pt, bool bold)
{
    wxFont f = w->GetFont();
    f.SetPointSize(std::max(7, f.GetPointSize() + delta_pt));
    f.SetWeight(bold ? wxFONTWEIGHT_BOLD : wxFONTWEIGHT_NORMAL);
    return f;
}

namespace {
wxColour mix(const wxColour& a, const wxColour& b, double t)
{
    return wxColour(a.Red() + (b.Red() - a.Red()) * t, a.Green() + (b.Green() - a.Green()) * t, a.Blue() + (b.Blue() - a.Blue()) * t);
}
} // namespace

// ------------------------------------------------------------------------------------------------ Button
Button::Button(wxWindow* parent, const wxString& label, Kind kind) : wxControl(parent, wxID_ANY, wxDefaultPosition, wxDefaultSize, wxBORDER_NONE), m_kind(kind)
{
    SetBackgroundStyle(wxBG_STYLE_PAINT);
    wxControl::SetLabel(label);
    SetCursor(wxCursor(wxCURSOR_HAND));
    Bind(wxEVT_PAINT, &Button::on_paint, this);
    Bind(wxEVT_ENTER_WINDOW, [this](wxMouseEvent&) { m_hover = true; Refresh(); });
    Bind(wxEVT_LEAVE_WINDOW, [this](wxMouseEvent&) { m_hover = m_down = false; Refresh(); });
    Bind(wxEVT_LEFT_DOWN, [this](wxMouseEvent&) {
        if (!IsEnabled()) return;
        m_down = true;
        CaptureMouse();
        Refresh();
    });
    Bind(wxEVT_LEFT_UP, [this](wxMouseEvent& e) {
        if (HasCapture()) ReleaseMouse();
        const bool fire = m_down && IsEnabled() && GetClientRect().Contains(e.GetPosition());
        m_down = false;
        Refresh();
        if (fire) {
            wxCommandEvent ev(wxEVT_BUTTON, GetId());
            ev.SetEventObject(this);
            ev.SetString(GetLabel());
            GetEventHandler()->ProcessEvent(ev);
        }
    });
    Bind(wxEVT_MOUSE_CAPTURE_LOST, [this](wxMouseCaptureLostEvent&) { m_down = false; Refresh(); });
}

bool Button::Enable(bool enable)
{
    const bool r = wxControl::Enable(enable);
    SetCursor(wxCursor(enable ? wxCURSOR_HAND : wxCURSOR_ARROW));
    Refresh();
    return r;
}

void Button::SetLabel(const wxString& label)
{
    wxControl::SetLabel(label);
    InvalidateBestSize();
    Refresh();
}

wxSize Button::DoGetBestSize() const
{
    wxClientDC dc(const_cast<Button*>(this));
    dc.SetFont(GetFont());
    const wxSize t = dc.GetTextExtent(GetLabel());
    return wxSize(t.x + FromDIP(28), t.y + FromDIP(16));
}

void Button::on_paint(wxPaintEvent&)
{
    wxAutoBufferedPaintDC dc(this);
    wxWindow* p = GetParent();
    dc.SetBackground(wxBrush(p ? p->GetBackgroundColour() : kAbyss));
    dc.Clear();
    std::unique_ptr<wxGraphicsContext> gc(wxGraphicsContext::Create(dc));
    if (!gc) return;
    const wxRect r = GetClientRect();
    const bool en = IsEnabled();
    wxColour fill, edge, text;
    switch (m_kind) {
    case Primary:   fill = kCyan;                       edge = kCyan;               text = kAbyss; break;
    case Danger:    fill = wxColour(0x3A, 0x16, 0x1C);  edge = kDanger;             text = kDanger; break;
    case Ghost:     fill = p ? p->GetBackgroundColour() : kCard; edge = kCardEdge;  text = kMist;  break;
    default:        fill = kDeep;                       edge = kCardEdge;           text = kFoam;  break;
    }
    if (en && m_hover)
        fill = mix(fill, kFoam, m_kind == Primary ? 0.18 : 0.08);
    if (en && m_down)
        fill = mix(fill, kAbyss, 0.25);
    if (!en) { // legible but clearly unavailable; the button keeps its identity (selected chip stays tinted)
        const wxColour bgc = p ? p->GetBackgroundColour() : kCard;
        if (m_kind == Primary) { fill = mix(bgc, kCyan, 0.16); edge = mix(bgc, kCyan, 0.30); text = mix(bgc, kFoam, 0.55); }
        else                   { fill = mix(bgc, kDeep, 0.55); edge = mix(bgc, kCardEdge, 0.65); text = mix(bgc, kMist, 0.68); }
    }
    gc->SetPen(wxPen(edge, 1));
    gc->SetBrush(wxBrush(fill));
    gc->DrawRoundedRectangle(0.5, 0.5, r.width - 1, r.height - 1, FromDIP(8));
    gc->SetFont(GetFont(), text);
    double tw, th;
    gc->GetTextExtent(GetLabel(), &tw, &th);
    gc->DrawText(GetLabel(), (r.width - tw) / 2, (r.height - th) / 2);
}

// ------------------------------------------------------------------------------------------------ Bar
Bar::Bar(wxWindow* parent) : wxControl(parent, wxID_ANY, wxDefaultPosition, wxDefaultSize, wxBORDER_NONE)
{
    SetBackgroundStyle(wxBG_STYLE_PAINT);
    Bind(wxEVT_PAINT, [this](wxPaintEvent&) {
        wxAutoBufferedPaintDC dc(this);
        wxWindow* p = GetParent();
        dc.SetBackground(wxBrush(p ? p->GetBackgroundColour() : kCard));
        dc.Clear();
        std::unique_ptr<wxGraphicsContext> gc(wxGraphicsContext::Create(dc));
        if (!gc) return;
        const wxRect r = GetClientRect();
        const double rad = r.height / 2.0;
        gc->SetPen(*wxTRANSPARENT_PEN);
        gc->SetBrush(wxBrush(kAbyss));
        gc->DrawRoundedRectangle(0, 0, r.width, r.height, rad);
        const double w = std::max(m_value > 0 ? r.height * 1.0 : 0.0, r.width * m_value / 100.0);
        if (w > 0) {
            gc->SetBrush(gc->CreateLinearGradientBrush(0, 0, r.width, 0, kOcean, kCyan));
            gc->DrawRoundedRectangle(0, 0, w, r.height, rad);
        }
    });
}

void Bar::SetValue(int percent)
{
    percent = std::clamp(percent, 0, 100);
    if (percent != m_value) {
        m_value = percent;
        Refresh();
    }
}

wxSize Bar::DoGetBestSize() const { return wxSize(FromDIP(120), FromDIP(10)); }

// ------------------------------------------------------------------------------------------------ Pill
Pill::Pill(wxWindow* parent) : wxControl(parent, wxID_ANY, wxDefaultPosition, wxDefaultSize, wxBORDER_NONE), m_colour(kMist)
{
    SetBackgroundStyle(wxBG_STYLE_PAINT);
    SetFont(font_of(this, 1, true));
    Bind(wxEVT_PAINT, [this](wxPaintEvent&) {
        wxAutoBufferedPaintDC dc(this);
        wxWindow* p = GetParent();
        dc.SetBackground(wxBrush(p ? p->GetBackgroundColour() : kDeep));
        dc.Clear();
        if (m_text.empty()) return;
        std::unique_ptr<wxGraphicsContext> gc(wxGraphicsContext::Create(dc));
        if (!gc) return;
        const wxRect r = GetClientRect();
        gc->SetPen(wxPen(m_colour, 1));
        gc->SetBrush(wxBrush(mix(p ? p->GetBackgroundColour() : kDeep, m_colour, 0.14)));
        gc->DrawRoundedRectangle(0.5, 0.5, r.width - 1, r.height - 1, (r.height - 1) / 2.0);
        const double d = FromDIP(8);
        gc->SetBrush(wxBrush(m_colour));
        gc->SetPen(*wxTRANSPARENT_PEN);
        gc->DrawEllipse(FromDIP(14), (r.height - d) / 2, d, d);
        gc->SetFont(GetFont(), m_colour);
        double tw, th;
        gc->GetTextExtent(m_text, &tw, &th);
        gc->DrawText(m_text, FromDIP(14) + d + FromDIP(8), (r.height - th) / 2);
    });
}

void Pill::Set(const wxString& text, const wxColour& colour)
{
    if (text == m_text && colour == m_colour) return;
    m_text = text;
    m_colour = colour;
    InvalidateBestSize();
    Refresh();
    if (GetParent()) GetParent()->Layout();
}

wxSize Pill::DoGetBestSize() const
{
    if (m_text.empty()) return wxSize(1, 1);
    wxClientDC dc(const_cast<Pill*>(this));
    dc.SetFont(GetFont());
    const wxSize t = dc.GetTextExtent(m_text);
    return wxSize(t.x + FromDIP(14 + 8 + 8 + 16), t.y + FromDIP(14));
}

// ------------------------------------------------------------------------------------------------ Nav
Nav::Nav(wxWindow* parent) : wxControl(parent, wxID_ANY, wxDefaultPosition, wxDefaultSize, wxBORDER_NONE)
{
    SetBackgroundStyle(wxBG_STYLE_PAINT);
    SetFont(font_of(this, 1, false));
    Bind(wxEVT_PAINT, [this](wxPaintEvent&) {
        wxAutoBufferedPaintDC dc(this);
        wxWindow* p = GetParent();
        dc.SetBackground(wxBrush(p ? p->GetBackgroundColour() : kAbyss));
        dc.Clear();
        std::unique_ptr<wxGraphicsContext> gc(wxGraphicsContext::Create(dc));
        if (!gc) return;
        const int row = FromDIP(42), pad = FromDIP(10);
        for (size_t i = 0; i < m_items.size(); ++i) {
            const double y = pad + i * row;
            const bool sel = (int) i == m_sel, hov = (int) i == m_hover;
            if (sel || hov) {
                gc->SetPen(*wxTRANSPARENT_PEN);
                gc->SetBrush(wxBrush(sel ? kDeep : mix(kAbyss, kDeep, 0.5)));
                gc->DrawRoundedRectangle(pad, y, GetClientSize().x - 2 * pad, row - FromDIP(4), FromDIP(8));
            }
            if (sel) {
                gc->SetBrush(wxBrush(kCyan));
                gc->DrawRoundedRectangle(pad, y + FromDIP(8), FromDIP(3), row - FromDIP(20), FromDIP(2));
            }
            wxFont f = GetFont();
            if (sel) f.SetWeight(wxFONTWEIGHT_BOLD);
            gc->SetFont(f, sel ? kFoam : kMist);
            double tw, th;
            gc->GetTextExtent(m_items[i], &tw, &th);
            gc->DrawText(m_items[i], pad + FromDIP(16), y + (row - FromDIP(4) - th) / 2);
        }
    });
    Bind(wxEVT_MOTION, [this](wxMouseEvent& e) {
        const int h = hit(e.GetPosition());
        if (h != m_hover) { m_hover = h; Refresh(); }
    });
    Bind(wxEVT_LEAVE_WINDOW, [this](wxMouseEvent&) { m_hover = -1; Refresh(); });
    Bind(wxEVT_LEFT_DOWN, [this](wxMouseEvent& e) {
        const int h = hit(e.GetPosition());
        if (h >= 0) Select(h);
    });
    Bind(wxEVT_LEFT_DCLICK, [this](wxMouseEvent& e) {
        const int h = hit(e.GetPosition());
        if (h < 0) return;
        Select(h);
        wxCommandEvent ev(wxEVT_LISTBOX_DCLICK, GetId());
        ev.SetEventObject(this);
        ev.SetInt(h);
        GetEventHandler()->ProcessEvent(ev);
    });
    SetCursor(wxCursor(wxCURSOR_HAND));
}

void Nav::Add(const wxString& label)
{
    m_items.push_back(label);
    InvalidateBestSize();
    Refresh();
}

int Nav::hit(const wxPoint& p) const
{
    const int row = FromDIP(42), pad = FromDIP(10);
    const int i = (p.y - pad) / row;
    return (p.y >= pad && i >= 0 && i < (int) m_items.size()) ? i : -1;
}

void Nav::Select(int index, bool notify)
{
    if (index < 0 || index >= (int) m_items.size()) return;
    const bool changed = index != m_sel;
    m_sel = index;
    Refresh();
    if (notify && changed) {
        wxCommandEvent ev(wxEVT_LISTBOX, GetId());
        ev.SetEventObject(this);
        ev.SetInt(index);
        GetEventHandler()->ProcessEvent(ev);
    }
}

wxSize Nav::DoGetBestSize() const
{
    wxClientDC dc(const_cast<Nav*>(this));
    dc.SetFont(GetFont());
    int w = 0;
    for (const auto& s : m_items) w = std::max(w, dc.GetTextExtent(s).x);
    return wxSize(w + FromDIP(60), FromDIP(20) + (int) m_items.size() * FromDIP(42));
}

// ------------------------------------------------------------------------------------------------ Card
wxPanel* make_card(wxWindow* parent)
{
    auto* p = new wxPanel(parent, wxID_ANY, wxDefaultPosition, wxDefaultSize, wxBORDER_NONE);
    p->SetBackgroundStyle(wxBG_STYLE_PAINT);
    p->SetBackgroundColour(kCard);
    p->Bind(wxEVT_PAINT, [p](wxPaintEvent&) {
        wxAutoBufferedPaintDC dc(p);
        wxWindow* par = p->GetParent();
        dc.SetBackground(wxBrush(par ? par->GetBackgroundColour() : kAbyss));
        dc.Clear();
        std::unique_ptr<wxGraphicsContext> gc(wxGraphicsContext::Create(dc));
        if (!gc) return;
        const wxRect r = p->GetClientRect();
        gc->SetPen(wxPen(kCardEdge, 1));
        gc->SetBrush(wxBrush(kCard));
        gc->DrawRoundedRectangle(0.5, 0.5, r.width - 1, r.height - 1, p->FromDIP(12));
    });
    return p;
}


// ------------------------------------------------------------------------------------------------ Slider
Slider::Slider(wxWindow* parent, int value, int lo, int hi) : wxControl(parent, wxID_ANY, wxDefaultPosition, wxDefaultSize, wxBORDER_NONE), m_lo(lo), m_hi(hi), m_value(value)
{
    SetBackgroundStyle(wxBG_STYLE_PAINT);
    SetCursor(wxCursor(wxCURSOR_HAND));
    Bind(wxEVT_PAINT, [this](wxPaintEvent&) {
        wxAutoBufferedPaintDC dc(this);
        wxWindow* p = GetParent();
        dc.SetBackground(wxBrush(p ? p->GetBackgroundColour() : kAbyss));
        dc.Clear();
        std::unique_ptr<wxGraphicsContext> gc(wxGraphicsContext::Create(dc));
        if (!gc) return;
        const wxRect r = GetClientRect();
        const double pad = FromDIP(10), cy = r.height / 2.0, th = FromDIP(6);
        const double w = r.width - 2 * pad;
        const double t = m_hi > m_lo ? double(m_value - m_lo) / (m_hi - m_lo) : 0.0;
        gc->SetPen(*wxTRANSPARENT_PEN);
        gc->SetBrush(wxBrush(kCardEdge));
        gc->DrawRoundedRectangle(pad, cy - th / 2, w, th, th / 2);
        gc->SetBrush(wxBrush(IsEnabled() ? kOcean : wxColour(0x2A, 0x4F, 0x5E)));
        gc->DrawRoundedRectangle(pad, cy - th / 2, w * t, th, th / 2);
        const double rr = FromDIP(8);
        gc->SetPen(wxPen(kAbyss, 2));
        gc->SetBrush(wxBrush(IsEnabled() ? kCyan : wxColour(0x2A, 0x4F, 0x5E)));
        gc->DrawEllipse(pad + w * t - rr, cy - rr, 2 * rr, 2 * rr);
    });
    Bind(wxEVT_LEFT_DOWN, [this](wxMouseEvent& e) { if (!IsEnabled()) return; m_drag = true; CaptureMouse(); set_from_x(e.GetX()); });
    Bind(wxEVT_MOTION, [this](wxMouseEvent& e) { if (m_drag) set_from_x(e.GetX()); });
    Bind(wxEVT_LEFT_UP, [this](wxMouseEvent&) { if (HasCapture()) ReleaseMouse(); m_drag = false; });
    Bind(wxEVT_MOUSE_CAPTURE_LOST, [this](wxMouseCaptureLostEvent&) { m_drag = false; });
}

void Slider::SetValue(int v)
{
    m_value = std::max(m_lo, std::min(m_hi, v));
    Refresh();
}

void Slider::set_from_x(int x)
{
    const double pad = FromDIP(10), w = GetClientSize().x - 2 * pad;
    const int v = m_lo + int(std::lround((x - pad) / std::max(1.0, w) * (m_hi - m_lo)));
    const int old = m_value;
    SetValue(v);
    if (old != m_value) {
        wxCommandEvent ev(wxEVT_SLIDER, GetId());
        ev.SetEventObject(this);
        ev.SetInt(m_value);
        GetEventHandler()->ProcessEvent(ev);
    }
}

// ------------------------------------------------------------------------------------------------ Toggle
Toggle::Toggle(wxWindow* parent, const wxString& label) : wxControl(parent, wxID_ANY, wxDefaultPosition, wxDefaultSize, wxBORDER_NONE)
{
    SetBackgroundStyle(wxBG_STYLE_PAINT);
    wxControl::SetLabel(label);
    SetCursor(wxCursor(wxCURSOR_HAND));
    Bind(wxEVT_PAINT, [this](wxPaintEvent&) {
        wxAutoBufferedPaintDC dc(this);
        wxWindow* p = GetParent();
        dc.SetBackground(wxBrush(p ? p->GetBackgroundColour() : kAbyss));
        dc.Clear();
        std::unique_ptr<wxGraphicsContext> gc(wxGraphicsContext::Create(dc));
        if (!gc) return;
        const wxRect r = GetClientRect();
        const double w = FromDIP(36), h = FromDIP(20), y = (r.height - h) / 2.0;
        const bool en = IsEnabled();
        const wxColour dimOn(0x1B, 0x4A, 0x58), dimOff(0x12, 0x2C, 0x38);
        gc->SetPen(wxPen(en ? (m_on ? kOcean : kCardEdge) : dimOff, 1));
        gc->SetBrush(wxBrush(en ? (m_on ? kOcean : kCard) : (m_on ? dimOn : dimOff)));
        gc->DrawRoundedRectangle(0.5, y, w, h, h / 2);
        const double kr = h / 2 - FromDIP(3);
        gc->SetPen(*wxTRANSPARENT_PEN);
        gc->SetBrush(wxBrush(en ? (m_on ? kFoam : kTide) : wxColour(0x3A, 0x62, 0x6E)));
        gc->DrawEllipse(m_on ? w - kr * 2 - FromDIP(3) : FromDIP(3), y + FromDIP(3), kr * 2, kr * 2);
        dc.SetFont(GetFont());
        dc.SetTextForeground(!en ? wxColour(0x4C, 0x75, 0x80) : (m_hover ? kFoam : kMist));
        const wxSize t = dc.GetTextExtent(GetLabel());
        dc.DrawText(GetLabel(), int(w) + FromDIP(10), (r.height - t.y) / 2);
    });
    Bind(wxEVT_ENTER_WINDOW, [this](wxMouseEvent&) { m_hover = true; Refresh(); });
    Bind(wxEVT_LEAVE_WINDOW, [this](wxMouseEvent&) { m_hover = false; Refresh(); });
    Bind(wxEVT_LEFT_UP, [this](wxMouseEvent&) {
        if (!IsEnabled()) return;
        m_on = !m_on;
        Refresh();
        wxCommandEvent ev(wxEVT_CHECKBOX, GetId());
        ev.SetEventObject(this);
        ev.SetInt(m_on ? 1 : 0);
        GetEventHandler()->ProcessEvent(ev);
    });
}

wxSize Toggle::DoGetBestSize() const
{
    wxClientDC dc(const_cast<Toggle*>(this));
    dc.SetFont(GetFont());
    const wxSize t = dc.GetTextExtent(GetLabel());
    return wxSize(FromDIP(36 + 10) + t.x + FromDIP(8), std::max(t.y, FromDIP(20)) + FromDIP(8));
}

// ------------------------------------------------------------------------------------------------ Stepper
Stepper::Stepper(wxWindow* parent, double lo, double hi, double val, double inc, int digits, const wxString& unit)
    : wxControl(parent, wxID_ANY, wxDefaultPosition, wxDefaultSize, wxBORDER_NONE), m_lo(lo), m_hi(hi), m_value(val), m_inc(inc), m_digits(digits), m_unit(unit)
{
    SetBackgroundStyle(wxBG_STYLE_PAINT);
    Bind(wxEVT_PAINT, [this](wxPaintEvent&) {
        wxAutoBufferedPaintDC dc(this);
        wxWindow* p = GetParent();
        dc.SetBackground(wxBrush(p ? p->GetBackgroundColour() : kAbyss));
        dc.Clear();
        std::unique_ptr<wxGraphicsContext> gc(wxGraphicsContext::Create(dc));
        if (!gc) return;
        const wxRect r = GetClientRect();
        gc->SetPen(wxPen(kCardEdge, 1));
        gc->SetBrush(wxBrush(kCard));
        gc->DrawRoundedRectangle(0.5, 0.5, r.width - 1, r.height - 1, FromDIP(8));
        const int bw = r.height;
        dc.SetFont(font_of(this, 2, true));
        for (int dir : {-1, 1}) {
            const int x0 = dir < 0 ? 0 : r.width - bw;
            if (m_hover == dir) {
                gc->SetPen(*wxTRANSPARENT_PEN);
                gc->SetBrush(wxBrush(kDeep));
                gc->DrawRoundedRectangle(x0 + 2, 2, bw - 4, r.height - 4, FromDIP(6));
            }
            dc.SetTextForeground(IsEnabled() ? kCyan : wxColour(0x2A, 0x4F, 0x5E));
            const wxString s = dir < 0 ? wxString(L"\u2212") : wxString("+");
            const wxSize t = dc.GetTextExtent(s);
            dc.DrawText(s, x0 + (bw - t.x) / 2, (r.height - t.y) / 2);
        }
        dc.SetFont(GetFont());
        dc.SetTextForeground(kFoam);
        const wxString txt = wxString::Format("%.*f", m_digits, m_value) + (m_unit.empty() ? wxString() : wxString(" ") + m_unit);
        const wxSize t = dc.GetTextExtent(txt);
        dc.DrawText(txt, (r.width - t.x) / 2, (r.height - t.y) / 2);
    });
    Bind(wxEVT_MOTION, [this](wxMouseEvent& e) {
        const int h = e.GetX() < GetClientSize().y ? -1 : (e.GetX() > GetClientSize().x - GetClientSize().y ? 1 : 0);
        if (h != m_hover) { m_hover = h; Refresh(); }
    });
    Bind(wxEVT_LEAVE_WINDOW, [this](wxMouseEvent&) { m_hover = 0; Refresh(); });
    Bind(wxEVT_LEFT_DOWN, [this](wxMouseEvent& e) {
        if (!IsEnabled()) return;
        const int bw = GetClientSize().y;
        if (e.GetX() < bw) step(-1);
        else if (e.GetX() > GetClientSize().x - bw) step(1);
    });
    Bind(wxEVT_MOUSEWHEEL, [this](wxMouseEvent& e) { if (IsEnabled() && e.GetWheelRotation() != 0) step(e.GetWheelRotation() > 0 ? 1 : -1); });
}

void Stepper::SetValue(double v)
{
    m_value = std::max(m_lo, std::min(m_hi, v));
    Refresh();
}

void Stepper::SetRange(double lo, double hi)
{
    m_lo = lo;
    m_hi = hi;
    SetValue(m_value);
}

void Stepper::step(int dir)
{
    const double old = m_value;
    SetValue(std::round((m_value + dir * m_inc) / m_inc) * m_inc);
    if (old != m_value) {
        wxCommandEvent ev(wxEVT_SPINCTRLDOUBLE, GetId());
        ev.SetEventObject(this);
        GetEventHandler()->ProcessEvent(ev);
    }
}

// ------------------------------------------------------------------------------------------------ Illustration
Illustration::Illustration(wxWindow* parent, Kind kind, int size_dip) : wxControl(parent, wxID_ANY, wxDefaultPosition, wxDefaultSize, wxBORDER_NONE), m_kind(kind)
{
    SetBackgroundStyle(wxBG_STYLE_PAINT);
    SetMinSize(wxSize(FromDIP(size_dip), FromDIP(size_dip)));
    SetMaxSize(wxSize(FromDIP(size_dip), FromDIP(size_dip)));
    Bind(wxEVT_PAINT, [this](wxPaintEvent&) {
        wxAutoBufferedPaintDC dc(this);
        wxWindow* p = GetParent();
        const wxColour bg = p ? p->GetBackgroundColour() : kAbyss;
        dc.SetBackground(wxBrush(bg));
        dc.Clear();
        std::unique_ptr<wxGraphicsContext> gc(wxGraphicsContext::Create(dc));
        if (!gc) return;
        const double u = double(GetClientSize().x) / 120.0; // drawing box is 120 x 120
        gc->Scale(u, u);
        const wxColour fillc = mix(bg, kDeep, 0.9), line = kTide, accent = kCyan;
        auto stroke = [&](const wxColour& c, double w = 2.5) { gc->SetPen(wxPen(c, std::max(1, int(w * u + 0.5)))); };
        auto fill   = [&](const wxColour& c) { gc->SetBrush(wxBrush(c)); };
        // soft halo
        gc->SetPen(*wxTRANSPARENT_PEN);
        fill(mix(bg, kDeep, 0.55));
        gc->DrawEllipse(10, 14, 100, 100);
        switch (m_kind) {
        case PrinterKind: {
            stroke(line); fill(fillc);
            gc->DrawRoundedRectangle(26, 28, 68, 62, 6);          // frame
            gc->StrokeLine(26, 44, 94, 44);                        // gantry
            stroke(accent, 3); gc->StrokeLine(52, 44, 68, 44);     // carriage
            stroke(accent, 3); gc->StrokeLine(60, 44, 60, 54);     // nozzle
            stroke(line); fill(mix(bg, kOcean, 0.5));
            gc->DrawRoundedRectangle(40, 74, 40, 10, 2);           // bed
            fill(accent); gc->SetPen(*wxTRANSPARENT_PEN);
            gc->DrawRoundedRectangle(52, 64, 16, 10, 2);           // printed object
            break;
        }
        case CloudKind: {
            stroke(line); fill(fillc);
            // outline = the shapes drawn with a pen, then the same shapes filled without a pen to hide the inner seams
            for (int pass = 0; pass < 2; ++pass) {
                if (pass == 0) stroke(line); else gc->SetPen(*wxTRANSPARENT_PEN);
                fill(fillc);
                gc->DrawEllipse(26, 56, 28, 28);
                gc->DrawEllipse(40, 40, 40, 40);
                gc->DrawEllipse(66, 52, 30, 30);
                gc->DrawRoundedRectangle(40, 62, 42, 22, 2);
            }
            stroke(accent, 3);
            gc->StrokeLine(60, 92, 60, 70);                         // arrow up
            gc->StrokeLine(52, 77, 60, 69); gc->StrokeLine(68, 77, 60, 69);
            break;
        }
        case CameraKind: {
            stroke(line); fill(fillc);
            gc->DrawRoundedRectangle(24, 40, 72, 48, 8);
            gc->DrawRoundedRectangle(44, 32, 32, 12, 3);
            stroke(accent, 3); fill(mix(bg, kOcean, 0.35));
            gc->DrawEllipse(44, 49, 32, 32);
            fill(accent); gc->SetPen(*wxTRANSPARENT_PEN);
            gc->DrawEllipse(55, 60, 10, 10);
            break;
        }
        case FolderKind: {
            stroke(line); fill(fillc);
            wxGraphicsPath path = gc->CreatePath();
            path.MoveToPoint(24, 46); path.AddLineToPoint(24, 38); path.AddLineToPoint(50, 38); path.AddLineToPoint(56, 46);
            path.AddLineToPoint(96, 46); path.AddLineToPoint(96, 88); path.AddLineToPoint(24, 88); path.CloseSubpath();
            gc->DrawPath(path);
            stroke(accent, 3);
            gc->StrokeLine(46, 68, 74, 68);                         // dashes: nothing inside
            gc->StrokeLine(52, 76, 68, 76);
            break;
        }
        case AccountKind: {
            stroke(line); fill(fillc);
            gc->DrawEllipse(44, 30, 32, 32);                        // head
            gc->DrawRoundedRectangle(28, 68, 54, 36, 18);          // shoulders
            stroke(accent, 3); fill(mix(bg, kOcean, 0.4));
            gc->DrawRoundedRectangle(74, 68, 26, 22, 4);            // lock
            gc->StrokeLine(80, 68, 80, 62); gc->StrokeLine(94, 68, 94, 62); gc->StrokeLine(80, 62, 94, 62);
            break;
        }
        case SearchKind: {
            stroke(line); fill(fillc);
            gc->DrawEllipse(34, 32, 42, 42);
            stroke(accent, 4);
            gc->StrokeLine(70, 68, 92, 90);
            stroke(line, 2); gc->StrokeLine(44, 50, 66, 50); gc->StrokeLine(44, 58, 58, 58);
            break;
        }
        }
    });
}

}}} // namespace Slic3r::GUI::pelagic_ui
