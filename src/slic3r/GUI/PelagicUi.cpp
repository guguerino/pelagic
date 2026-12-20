#include "PelagicUi.hpp"

#include <wx/dcbuffer.h>
#include <wx/graphics.h>
#include <wx/dcclient.h>
#include <wx/event.h>
#include <algorithm>

namespace Slic3r { namespace GUI { namespace pelagic_ui {

const wxColour kAbyss(0x04, 0x14, 0x1D), kDeep(0x0B, 0x3B, 0x4D), kCard(0x0A, 0x22, 0x2E), kCardEdge(0x14, 0x3C, 0x4B), kCyan(0x5B, 0xE6, 0xD6),
    kOcean(0x0F, 0x9B, 0xB0), kFoam(0xF2, 0xFF, 0xFD), kMist(0x9F, 0xD9, 0xD3), kTide(0x5F, 0x8F, 0x96), kWarn(0xF5, 0xB9, 0x4A),
    kDanger(0xFF, 0x6B, 0x6B), kOk(0x6B, 0xE5, 0x9B);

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
    if (!en) {
        fill = mix(p ? p->GetBackgroundColour() : kCard, kDeep, 0.5);
        edge = kCardEdge;
        text = kTide;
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

}}} // namespace Slic3r::GUI::pelagic_ui
