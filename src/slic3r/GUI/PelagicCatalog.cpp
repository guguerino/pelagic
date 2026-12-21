#include "PelagicCatalog.hpp"
#include "PelagicUi.hpp"

#include "libslic3r/Utils.hpp"

#include <boost/filesystem.hpp>
#include <boost/algorithm/string.hpp>
#include <nlohmann/json.hpp>
#include <wx/dcbuffer.h>
#include <wx/dialog.h>
#include <wx/graphics.h>
#include <wx/sizer.h>
#include <wx/scrolwin.h>
#include <wx/stattext.h>
#include <wx/timer.h>
#include <wx/weakref.h>
#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <map>
#include <memory>

namespace fs = boost::filesystem;

namespace Slic3r { namespace GUI { namespace pelagic_ui {

namespace {

wxString PT(const std::string& u) { return wxString::FromUTF8(u.c_str()); }
wxString PT(const char* u) { return wxString::FromUTF8(u); }

wxColour blend(const wxColour& a, const wxColour& b, double t)
{
    return wxColour(a.Red() + (b.Red() - a.Red()) * t, a.Green() + (b.Green() - a.Green()) * t, a.Blue() + (b.Blue() - a.Blue()) * t);
}

// Release month (yyyymm) of the models Pelagic can name. Values are approximate (the vendors do not publish them in
// the profiles); a model missing here is listed after the dated ones.
const std::map<std::string, int>& release_table()
{
    static const std::map<std::string, int> t = {
        // Flashforge
        {"Flashforge Adventurer 3 Series", 201808}, {"Flashforge Adventurer 4 Series", 201910}, {"Flashforge Adventurer A5", 202110},
        {"Flashforge Guider 2s", 202009}, {"Flashforge Adventurer 5M", 202304}, {"Flashforge Adventurer 5M Pro", 202309},
        {"Flashforge Guider 3 Ultra", 202309}, {"Flashforge Guider4", 202405}, {"Flashforge Guider4 Pro", 202405},
        {"Flashforge AD5X", 202503}, {"Flashforge Artemis", 202506}, {"Flashforge Creator 5", 202510}, {"Flashforge Creator 5 Pro", 202510},
        // Bambu Lab
        {"Bambu Lab X1", 202207}, {"Bambu Lab X1 Carbon", 202207}, {"Bambu Lab P1P", 202305}, {"Bambu Lab A1 mini", 202309},
        {"Bambu Lab P1S", 202310}, {"Bambu Lab X1E", 202311}, {"Bambu Lab A1", 202312}, {"Bambu Lab H2D", 202503},
        {"Bambu Lab H2S", 202508}, {"Bambu Lab P2S", 202509}, {"Bambu Lab H2D Pro", 202510}, {"Bambu Lab H2C", 202511},
        {"Bambu Lab A2L", 202601}, {"Bambu Lab X2D", 202603},
        // Creality
        {"Creality CR-10", 201606}, {"Creality CR-10 Max", 201806}, {"Creality Ender-3", 201801}, {"Creality Ender-3 Pro", 201808},
        {"Creality Ender-5", 201905}, {"Creality Ender-5 Pro (2019)", 201908}, {"Creality Ender-5 Plus", 201906}, {"Creality Ender-5S", 201909},
        {"Creality Ender-2 Pro", 201911}, {"Creality CR-20 Pro", 201910}, {"Creality CR-10 V2", 201907}, {"Creality CR-10S Pro V2", 201911},
        {"Creality CR-10 V3", 202003}, {"Creality CR-10 Smart", 202008}, {"Creality CR-6 SE", 202009}, {"Creality CR-6 Max", 202010},
        {"Creality Ender-6", 202007}, {"Creality Ender-3 V2", 202006}, {"Creality Ender-3 Max", 202008}, {"Creality CR-10 Smart Pro", 202107},
        {"Creality CR-M4", 202108}, {"Creality Ender-3 S1", 202108}, {"Creality Ender-5 S1", 202111}, {"Creality Ender-5 Max", 202110},
        {"Creality Sermoon V1", 202203}, {"Creality Sermoon V1 Pro", 202303}, {"Creality Sermoon D3", 202206}, {"Creality Sermoon D3 Pro", 202306},
        {"Creality Sermoon M300", 202204}, {"Creality CR-10 SE", 202205}, {"Creality Ender-3 Neo", 202205}, {"Creality Ender-3 V2 Neo", 202205},
        {"Creality Ender-3 Max Neo", 202206}, {"Creality Ender-3 S1 Pro", 202207}, {"Creality Ender-3 S1 Plus", 202207}, {"Creality Ender-3 S1 Sonic", 202209},
        {"Creality Ender-5 S1 Sonic", 202209}, {"Creality K1", 202304}, {"Creality K1 Max", 202307}, {"Creality CR-M4 SE", 202310},
        {"Creality Ender-3 V3 SE", 202311}, {"Creality K1 SE", 202312}, {"Creality K1C", 202312}, {"Creality Ender-3 V3 KE", 202403},
        {"Creality Ender-3 V3 Plus", 202405}, {"Creality Ender-3 V3", 202406}, {"Creality Hi", 202409}, {"Creality K2 Plus", 202412},
        {"Creality K2 Pro", 202506}, {"Creality SPARKX i7", 202506}, {"Creality K2 SE", 202508}, {"Creality K2", 202509}, {"Creality Ender-3 V4", 202603},
        // Anycubic
        {"Anycubic i3 Mega S", 201803}, {"Anycubic Chiron", 201803}, {"Anycubic Predator", 201907}, {"Anycubic 4Max Pro", 201905},
        {"Anycubic 4Max Pro 2", 202006}, {"Anycubic Vyper", 202106}, {"Anycubic Kobra", 202201}, {"Anycubic Kobra Max", 202207},
        {"Anycubic Kobra Plus", 202207}, {"Anycubic Kobra Neo", 202210}, {"Anycubic Kobra 2", 202311}, {"Anycubic Kobra 2 Pro", 202311},
        {"Anycubic Kobra 2 Neo", 202312}, {"Anycubic Kobra 2 Plus", 202403}, {"Anycubic Kobra 2 Max", 202403}, {"Anycubic Kobra 3", 202403},
        {"Anycubic Kobra S1", 202411}, {"Anycubic Kobra 3 Max", 202411}, {"Anycubic Kobra S1 Max", 202506}, {"Anycubic Kobra X", 202507},
        {"Anycubic Kobra 3 V2", 202504}, {"Anycubic Kobra 3 Max V2", 202508},
    };
    return t;
}

std::string brand_name(const std::string& vendor)
{
    if (vendor == "BBL") return "Bambu Lab";
    return vendor;
}

bool has_any(const std::string& s, std::initializer_list<const char*> keys)
{
    for (const char* k : keys)
        if (s.find(k) != std::string::npos) return true;
    return false;
}

void classify(ModelInfo& m)
{
    if (m.vendor == "Flashforge") {
        m.cloud = m.lan = m.camera = true;
        m.connection_note = "Plugin oficial da Flashforge: controle completo pela conta (nuvem) e pela rede local, com câmera.";
    } else if (m.vendor == "BBL") {
        m.cloud = m.lan = m.camera = true;
        m.connection_note = "Nuvem Bambu e modo LAN pelo plugin de rede da Bambu Lab (instalado à parte), com câmera.";
    } else if (m.vendor == "Creality") {
        const bool klipper = has_any(m.name, {" K1", " K2", " Hi", "SPARKX", "Ender-3 V3", "Ender-3 V4", "Sermoon", "Ender-5 Max"});
        m.lan = true;
        m.cloud = klipper; // Creality Cloud lists the Wi-Fi printers of the account (K1 / K2 / Hi / Ender-3 V3 ...)
        m.camera = klipper;
        m.connection_note = klipper ? "Conta Creality Cloud: estado ao vivo, pausar, continuar, cancelar e luz, de qualquer lugar. Rede local por Moonraker/Klipper (envio e câmera)."
                                    : "Rede local via OctoPrint, Moonraker ou placa Wi-Fi compatível.";
    } else if (m.vendor == "Anycubic") {
        const bool modern = has_any(m.name, {"Kobra 2", "Kobra 3", "Kobra S1", "Kobra X"});
        m.lan = true;
        m.cloud = modern; // Anycubic Cloud (experimental): state and pause / resume / cancel
        m.camera = modern;
        m.connection_note = modern ? "Conta Anycubic Cloud (experimental): estado e pausar, continuar, cancelar. Rede local por Moonraker (Rinkhals) ou OctoPrint."
                                   : "Rede local por OctoPrint ou Klipper.";
    } else {
        m.lan = true;
        m.connection_note = "Rede local por OctoPrint, Moonraker, PrusaLink ou o protocolo nativo do fabricante, conforme o modelo.";
    }
}

std::string short_of(const std::string& brand, const std::string& name)
{
    if (boost::istarts_with(name, brand + " ")) return name.substr(brand.size() + 1);
    return name;
}

std::vector<BrandInfo> build_catalog()
{
    std::vector<BrandInfo> out;
    const fs::path         root = fs::path(Slic3r::resources_dir()) / "profiles";
    boost::system::error_code ec;
    if (!fs::exists(root, ec))
        return out;
    for (fs::directory_iterator it(root, ec), end; !ec && it != end; it.increment(ec)) {
        const fs::path p = it->path();
        if (p.extension() != ".json")
            continue;
        const std::string vendor = p.stem().string();
        try {
            std::ifstream f(p.string());
            nlohmann::json j = nlohmann::json::parse(f, nullptr, true, true);
            if (!j.contains("machine_model_list"))
                continue;
            BrandInfo b;
            b.vendor = vendor;
            b.name   = brand_name(vendor);
            for (auto& m : j["machine_model_list"]) {
                if (!m.contains("name"))
                    continue;
                ModelInfo mi;
                mi.vendor     = vendor;
                mi.brand      = b.name;
                mi.name       = m["name"].get<std::string>();
                mi.short_name = short_of(b.name, mi.name);
                auto r        = release_table().find(mi.name);
                mi.release    = r == release_table().end() ? 0 : r->second;
                const fs::path cover = root / vendor / (mi.name + "_cover.png");
                if (fs::exists(cover, ec))
                    mi.cover = cover.string();
                classify(mi);
                b.cloud = b.cloud || mi.cloud;
                b.lan   = b.lan || mi.lan;
                b.models.push_back(std::move(mi));
            }
            if (b.models.empty())
                continue;
            std::stable_sort(b.models.begin(), b.models.end(), [](const ModelInfo& a, const ModelInfo& c) {
                if ((a.release != 0) != (c.release != 0)) return a.release != 0; // dated first
                if (a.release != c.release) return a.release > c.release;       // newest first
                return a.name < c.name;
            });
            b.featured = vendor == "Flashforge" || vendor == "BBL" || vendor == "Creality" || vendor == "Anycubic";
            b.cloud_note = "";
            out.push_back(std::move(b));
        } catch (...) {
        }
    }
    auto order = [](const std::string& v) {
        if (v == "Flashforge") return 0;
        if (v == "BBL") return 1;
        if (v == "Creality") return 2;
        if (v == "Anycubic") return 3;
        return 4;
    };
    std::sort(out.begin(), out.end(), [&](const BrandInfo& a, const BrandInfo& b) {
        const int oa = order(a.vendor), ob = order(b.vendor);
        if (oa != ob) return oa < ob;
        return boost::to_lower_copy(a.name) < boost::to_lower_copy(b.name);
    });
    return out;
}

// Reads "key" from a machine preset json, following "inherits" inside the same machine folder.
bool preset_value(const fs::path& dir, const std::string& file_stem, const char* key, nlohmann::json& result, int depth = 0)
{
    if (depth > 5) return false;
    const fs::path f = dir / (file_stem + ".json");
    boost::system::error_code ec;
    if (!fs::exists(f, ec)) return false;
    try {
        std::ifstream  in(f.string());
        nlohmann::json j = nlohmann::json::parse(in, nullptr, true, true);
        if (j.contains(key)) { result = j[key]; return true; }
        if (j.contains("inherits") && j["inherits"].is_string())
            return preset_value(dir, j["inherits"].get<std::string>(), key, result, depth + 1);
    } catch (...) {
    }
    return false;
}

} // namespace

const std::vector<BrandInfo>& catalog()
{
    static std::vector<BrandInfo> c = build_catalog();
    return c;
}

const BrandInfo* find_brand(const std::string& vendor)
{
    for (auto& b : catalog())
        if (b.vendor == vendor) return &b;
    return nullptr;
}

const ModelInfo* guess_model(const std::string& text, const std::string& vendor_hint)
{
    if (text.empty()) return nullptr;
    const std::string t = boost::to_lower_copy(text);
    const ModelInfo*  best = nullptr;
    size_t            best_len = 0;
    for (auto& b : catalog()) {
        if (!vendor_hint.empty() && b.vendor != vendor_hint) continue;
        for (auto& m : b.models) {
            const std::string n = boost::to_lower_copy(m.name), s = boost::to_lower_copy(m.short_name);
            size_t score = 0;
            if (t == n) score = 1000 + n.size();
            else if (t.find(n) != std::string::npos) score = 500 + n.size();
            else if (t == s) score = 400 + s.size();
            else if (s.size() >= 3 && t.find(s) != std::string::npos) score = 100 + s.size();
            if (score > best_len) { best_len = score; best = &m; }
        }
    }
    return best;
}

void load_details(ModelInfo& m)
{
    if (m.details_loaded) return;
    m.details_loaded = true;
    const fs::path root = fs::path(Slic3r::resources_dir()) / "profiles" / m.vendor;
    const fs::path mdir = root / "machine";
    boost::system::error_code ec;
    try {
        // the model file lists the nozzles
        std::ifstream in((mdir / (m.name + ".json")).string());
        if (in) {
            nlohmann::json j = nlohmann::json::parse(in, nullptr, true, true);
            if (j.contains("nozzle_diameter") && j["nozzle_diameter"].is_string()) {
                std::string n = j["nozzle_diameter"].get<std::string>();
                boost::replace_all(n, ";", " / ");
                m.nozzles = n + " mm";
            }
        }
    } catch (...) {
    }
    // a machine preset of that model (0.4 first) gives the bed
    std::string best;
    for (fs::directory_iterator it(mdir, ec), end; !ec && it != end; it.increment(ec)) {
        const std::string stem = it->path().stem().string();
        if (it->path().extension() != ".json" || !boost::istarts_with(stem, m.name)) continue;
        // only "<model> 0.4 nozzle" / "<model> (0.4 nozzle)" and the like, not longer model names
        const std::string rest = stem.substr(m.name.size());
        if (rest.empty() || rest[0] != ' ' || rest.find("nozzle") == std::string::npos) continue;
        if (rest.find("0.4") != std::string::npos) { best = stem; break; }
        if (best.empty()) best = stem;
    }
    if (best.empty()) return;
    nlohmann::json v;
    if (preset_value(mdir, best, "printable_area", v)) {
        try {
            double minx = 1e9, miny = 1e9, maxx = -1e9, maxy = -1e9;
            auto   add = [&](const std::string& pt) {
                double x = 0, y = 0;
                const size_t xp = pt.find('x'); // not sscanf: "0x0" would be read as a hex number
                bool ok = false;
                if (xp != std::string::npos && xp > 0) {
                    try { x = std::stod(pt.substr(0, xp)); y = std::stod(pt.substr(xp + 1)); ok = true; } catch (...) {}
                }
                if (ok) {
                    minx = std::min(minx, x); maxx = std::max(maxx, x);
                    miny = std::min(miny, y); maxy = std::max(maxy, y);
                }
            };
            if (v.is_array()) for (auto& e : v) add(e.get<std::string>());
            else if (v.is_string()) {
                std::vector<std::string> parts;
                boost::split(parts, v.get<std::string>(), boost::is_any_of(","));
                for (auto& s : parts) add(s);
            }
            if (maxx > minx) { m.bed_x = maxx - minx; m.bed_y = maxy - miny; }
        } catch (...) {
        }
    }
    if (preset_value(mdir, best, "printable_height", v)) {
        try { m.bed_z = v.is_string() ? std::stod(v.get<std::string>()) : v.get<double>(); } catch (...) {}
    }
}

wxString release_text(const ModelInfo& m)
{
    if (m.release == 0) return PT("Lançamento não informado");
    static const char* months[] = {"jan", "fev", "mar", "abr", "mai", "jun", "jul", "ago", "set", "out", "nov", "dez"};
    const int          mm = m.release % 100;
    return wxString::Format("%s/%d", mm >= 1 && mm <= 12 ? months[mm - 1] : "", m.release / 100);
}

wxImage load_cover(const std::string& path, int size)
{
    if (path.empty()) return wxImage();
    static std::map<std::pair<std::string, int>, wxImage> cache;
    auto key = std::make_pair(path, size);
    auto it  = cache.find(key);
    if (it != cache.end()) return it->second;
    wxImage img;
    if (img.LoadFile(wxString::FromUTF8(path.c_str()), wxBITMAP_TYPE_PNG) && img.IsOk()) {
        const double s = std::min(1.0, std::min(double(size) / img.GetWidth(), double(size) / img.GetHeight()));
        img            = img.Scale(std::max(1, int(img.GetWidth() * s)), std::max(1, int(img.GetHeight() * s)), wxIMAGE_QUALITY_HIGH);
    } else
        img = wxImage();
    cache[key] = img;
    return img;
}

// ------------------------------------------------------------------------------------------------ Tile
Tile::Tile(wxWindow* parent, const wxSize& size) : wxControl(parent, wxID_ANY, wxDefaultPosition, wxDefaultSize, wxBORDER_NONE)
{
    SetBackgroundStyle(wxBG_STYLE_PAINT);
    SetMinSize(wxSize(FromDIP(size.x), FromDIP(size.y)));
    SetCursor(wxCursor(wxCURSOR_HAND));
    Bind(wxEVT_ENTER_WINDOW, [this](wxMouseEvent&) { m_hover = true; Refresh(); });
    Bind(wxEVT_LEAVE_WINDOW, [this](wxMouseEvent&) { m_hover = false; m_info_hover = false; Refresh(); });
    Bind(wxEVT_MOTION, [this](wxMouseEvent& e) {
        const bool h = m_info && info_rect().Contains(e.GetPosition());
        if (h != m_info_hover) { m_info_hover = h; Refresh(); }
        e.Skip();
    });
    Bind(wxEVT_LEFT_UP, [this](wxMouseEvent& e) {
        if (m_info && info_rect().Contains(e.GetPosition())) {
            wxCommandEvent ev(wxEVT_MENU, GetId());
            ev.SetEventObject(this);
            ProcessWindowEvent(ev);
        } else {
            wxCommandEvent ev(wxEVT_BUTTON, GetId());
            ev.SetEventObject(this);
            ProcessWindowEvent(ev);
        }
    });
    Bind(wxEVT_PAINT, [this](wxPaintEvent&) {
        wxAutoBufferedPaintDC dc(this);
        wxWindow*             p = GetParent();
        dc.SetBackground(wxBrush(p ? p->GetBackgroundColour() : kAbyss));
        dc.Clear();
        std::unique_ptr<wxGraphicsContext> gc(wxGraphicsContext::Create(dc));
        if (!gc) return;
        const wxRect r = GetClientRect();
        const double R = FromDIP(14);
        gc->SetPen(wxPen(m_selected ? kCyan : (m_hover ? kOcean : kCardEdge), m_hover || m_selected ? 2 : 1));
        gc->SetBrush(wxBrush(m_hover ? blend(kCard, kDeep, 0.35) : kCard));
        gc->DrawRoundedRectangle(1, 1, r.width - 2, r.height - 2, R);

        // picture area
        const double top = FromDIP(46); // strip for the status badge and the info button; the picture never goes under it
        const double ph  = r.height * 0.58;
        gc->SetPen(*wxTRANSPARENT_PEN);
        gc->SetBrush(wxBrush(blend(kCard, kDeep, 0.55)));
        gc->DrawRoundedRectangle(FromDIP(8), top, r.width - FromDIP(16), ph - top, FromDIP(10));
        if (m_img.IsOk()) {
            const wxBitmap& bmp = m_bmp;
            const double iw = bmp.GetWidth(), ih = bmp.GetHeight();
            const double s  = std::min((r.width - FromDIP(28)) / iw, (ph - top - FromDIP(12)) / ih);
            const double w = iw * s, h = ih * s;
            gc->DrawBitmap(bmp, (r.width - w) / 2, top + (ph - top - h) / 2, w, h);
        } else {
            gc->SetFont(wxFont(wxFontInfo(FromDIP(34)).Bold()), blend(kCard, kTide, 0.5));
            double tw, th;
            const wxString glyph = m_title.empty() ? wxString("?") : wxString(m_title.Left(1).Upper());
            gc->GetTextExtent(glyph, &tw, &th);
            gc->DrawText(glyph, (r.width - tw) / 2, top + (ph - top - th) / 2);
        }

        auto pill = [&](double x, double y, const Badge& b, bool dot) {
            wxFont f = GetFont();
            f.SetPointSize(std::max(7, f.GetPointSize() - 1));
            f.SetWeight(wxFONTWEIGHT_BOLD);
            gc->SetFont(f, b.colour);
            double tw, th;
            gc->GetTextExtent(b.text, &tw, &th);
            const double pad = FromDIP(8), dd = dot ? FromDIP(7) + FromDIP(5) : 0;
            const double w = tw + pad * 2 + dd, h = th + FromDIP(6);
            gc->SetPen(wxPen(b.colour, 1));
            gc->SetBrush(wxBrush(blend(kCard, b.colour, 0.16)));
            gc->DrawRoundedRectangle(x, y, w, h, h / 2);
            if (dot) {
                gc->SetPen(*wxTRANSPARENT_PEN);
                gc->SetBrush(wxBrush(b.colour));
                gc->DrawEllipse(x + pad, y + (h - FromDIP(7)) / 2, FromDIP(7), FromDIP(7));
            }
            gc->SetFont(f, b.colour);
            gc->DrawText(b.text, x + pad + dd, y + (h - th) / 2);
            return w;
        };
        if (!m_status.text.empty())
            pill(FromDIP(14), FromDIP(12), m_status, true);

        // info button
        if (m_info) {
            const wxRect ir = info_rect();
            gc->SetPen(wxPen(m_info_hover ? kCyan : kMist, 1));
            gc->SetBrush(wxBrush(m_info_hover ? blend(kCard, kCyan, 0.2) : kCard));
            gc->DrawEllipse(ir.x, ir.y, ir.width, ir.height);
            wxFont f = GetFont();
            f.SetWeight(wxFONTWEIGHT_BOLD);
            gc->SetFont(f, m_info_hover ? kCyan : kMist);
            double tw, th;
            gc->GetTextExtent("i", &tw, &th);
            gc->DrawText("i", ir.x + (ir.width - tw) / 2, ir.y + (ir.height - th) / 2);
        }

        // texts
        double y = ph + FromDIP(8);
        wxFont tf = GetFont();
        tf.SetPointSize(tf.GetPointSize() + 2);
        tf.SetWeight(wxFONTWEIGHT_BOLD);
        gc->SetFont(tf, kFoam);
        double tw, th;
        wxString t = m_title;
        gc->GetTextExtent(t, &tw, &th);
        while (tw > r.width - FromDIP(28) && t.length() > 3) {
            t.RemoveLast();
            gc->GetTextExtent(t + wxString::FromUTF8("…"), &tw, &th);
        }
        if (t != m_title) t += wxString::FromUTF8("…");
        gc->DrawText(t, FromDIP(14), y);
        y += th + FromDIP(2);
        wxFont sf = GetFont();
        gc->SetFont(sf, kMist);
        wxString s = m_sub;
        gc->GetTextExtent(s, &tw, &th);
        while (tw > r.width - FromDIP(28) && s.length() > 3) {
            s.RemoveLast();
            gc->GetTextExtent(s + wxString::FromUTF8("…"), &tw, &th);
        }
        if (s != m_sub) s += wxString::FromUTF8("…");
        gc->DrawText(s, FromDIP(14), y);

        // badges along the bottom
        double x = FromDIP(14);
        const double by = r.height - FromDIP(14) - FromDIP(22);
        for (auto& b : m_badges) {
            const double w = pill(x, by, b, false);
            x += w + FromDIP(6);
        }
    });
}

wxRect Tile::info_rect() const
{
    const wxRect r = GetClientRect();
    const int    d = FromDIP(24);
    return wxRect(r.width - d - FromDIP(14), FromDIP(11), d, d);
}

void Tile::set(const wxString& title, const wxString& subtitle, const wxImage& image, const std::vector<Badge>& badges, const Badge& status, bool info_button)
{
    m_title  = title;
    m_sub    = subtitle;
    m_img    = image;
    m_bmp    = image.IsOk() ? wxBitmap(image) : wxBitmap();
    m_badges = badges;
    m_status = status;
    m_info   = info_button;
    Refresh();
}

// ------------------------------------------------------------------------------------------------ Flow
Flow::Flow(wxWindow* parent, int gap_dip) : wxPanel(parent), m_gap(gap_dip)
{
    SetBackgroundColour(kAbyss);
    Bind(wxEVT_SIZE, [this](wxSizeEvent& e) { e.Skip(); Relayout(); });
}

wxSize Flow::DoGetBestSize() const
{
    int minw = 0;
    for (wxWindow* c : GetChildren()) minw = std::max(minw, c->GetMinSize().x);
    return wxSize(minw, std::max(1, m_h));
}

void Flow::Clear()
{
    DestroyChildren();
    m_h = 0;
    SetMinSize(wxSize(-1, 1));
}

void Flow::Relayout()
{
    const int w = GetClientSize().x;
    if (w <= 0) return;
    const int gap = FromDIP(m_gap);
    // columns that fit, then stretch the tiles so the rows fill the whole width
    int minw = 0;
    for (wxWindow* c : GetChildren()) if (c->GetName() != "flow-break") minw = std::max(minw, c->GetMinSize().x);
    const int cols = minw > 0 ? std::max(1, (w + gap) / (minw + gap)) : 1;
    const int cw   = cols > 0 && minw > 0 ? (w - gap * (cols - 1)) / cols : minw;
    int x = 0, y = 0, row_h = 0, col = 0;
    for (wxWindow* c : GetChildren()) {
        const wxSize s = c->GetMinSize();
        if (c->GetName() == "flow-break") { // full-width heading: always on its own row
            if (col > 0 || row_h > 0) { y += row_h + gap; }
            c->SetSize(0, y, w, s.y);
            y += s.y + gap / 2;
            x = 0; col = 0; row_h = 0;
            continue;
        }
        if (col == cols) { x = 0; col = 0; y += row_h + gap; row_h = 0; }
        c->SetSize(x, y, std::max(cw, s.x), s.y);
        x += std::max(cw, s.x) + gap;
        ++col;
        row_h = std::max(row_h, s.y);
    }
    const int h = GetChildren().empty() ? 1 : y + row_h;
    if (h != m_h) {
        m_h = h;
        SetMinSize(wxSize(-1, h));
        InvalidateBestSize();
        if (wxWindow* p = GetParent())
            p->CallAfter([p] {
                p->Layout();
                if (auto* sc = wxDynamicCast(p, wxScrolledWindow)) sc->FitInside();
            });
    }
}

// ------------------------------------------------------------------------------------------------ details
namespace {
// Rounded pill with a coloured dot, used for the connection/status rows of the detail dialog.
class Chip : public wxControl
{
public:
    Chip(wxWindow* parent, const wxString& text, const wxColour& colour, bool dot = true) : wxControl(parent, wxID_ANY, wxDefaultPosition, wxDefaultSize, wxBORDER_NONE), m_t(text), m_c(colour), m_dot(dot)
    {
        SetBackgroundStyle(wxBG_STYLE_PAINT);
        wxFont f = GetFont();
        f.SetWeight(wxFONTWEIGHT_BOLD);
        SetFont(f);
        Bind(wxEVT_PAINT, [this](wxPaintEvent&) {
            wxAutoBufferedPaintDC dc(this);
            wxWindow* p = GetParent();
            dc.SetBackground(wxBrush(p ? p->GetBackgroundColour() : kAbyss));
            dc.Clear();
            std::unique_ptr<wxGraphicsContext> gc(wxGraphicsContext::Create(dc));
            if (!gc) return;
            const wxRect r = GetClientRect();
            gc->SetPen(wxPen(m_c, 1));
            gc->SetBrush(wxBrush(blend(p ? p->GetBackgroundColour() : kAbyss, m_c, 0.16)));
            gc->DrawRoundedRectangle(0.5, 0.5, r.width - 1, r.height - 1, (r.height - 1) / 2.0);
            double x = FromDIP(10);
            if (m_dot) {
                gc->SetPen(*wxTRANSPARENT_PEN);
                gc->SetBrush(wxBrush(m_c));
                const double d = FromDIP(7);
                gc->DrawEllipse(x, (r.height - d) / 2, d, d);
                x += d + FromDIP(6);
            }
            gc->SetFont(GetFont(), m_c);
            double tw, th;
            gc->GetTextExtent(m_t, &tw, &th);
            gc->DrawText(m_t, x, (r.height - th) / 2);
        });
    }

protected:
    wxSize DoGetBestSize() const override
    {
        wxClientDC dc(const_cast<Chip*>(this));
        dc.SetFont(GetFont());
        const wxSize t = dc.GetTextExtent(m_t);
        return wxSize(t.x + FromDIP(m_dot ? 36 : 22), t.y + FromDIP(10));
    }

private:
    wxString m_t;
    wxColour m_c;
    bool     m_dot;
};

wxPanel* spec_tile(wxWindow* parent, const wxString& label, const wxString& value)
{
    auto* p = make_card(parent);
    auto* v = new wxBoxSizer(wxVERTICAL);
    auto* l = new wxStaticText(p, wxID_ANY, label.Upper());
    l->SetForegroundColour(kTide);
    wxFont lf = l->GetFont();
    lf.SetPointSize(std::max(7, lf.GetPointSize() - 2));
    lf.SetWeight(wxFONTWEIGHT_BOLD);
    l->SetFont(lf);
    auto* t = new wxStaticText(p, wxID_ANY, value);
    t->SetForegroundColour(kFoam);
    wxFont tf = t->GetFont();
    tf.SetPointSize(tf.GetPointSize() + 2);
    tf.SetWeight(wxFONTWEIGHT_BOLD);
    t->SetFont(tf);
    v->Add(l, 0, wxLEFT | wxRIGHT | wxTOP, 12);
    v->Add(t, 0, wxLEFT | wxRIGHT | wxBOTTOM | wxTOP, 12);
    v->GetItem(t)->SetBorder(12);
    p->SetSizer(v);
    return p;
}

class DetailsDialog : public wxDialog
{
public:
    DetailsDialog(wxWindow* parent, const wxString& title, const wxString& sub, const wxImage& image, const std::vector<Badge>& badges,
                  const std::vector<DetailRow>& specs, const std::vector<ConnRow>& conns, const wxString& note, const wxString& primary)
        : wxDialog(parent, wxID_ANY, title, wxDefaultPosition, wxDefaultSize, wxDEFAULT_DIALOG_STYLE)
    {
        SetBackgroundColour(kAbyss);
        auto* root = new wxBoxSizer(wxHORIZONTAL);

        // picture plate
        auto* pic = new wxPanel(this, wxID_ANY, wxDefaultPosition, wxSize(FromDIP(300), FromDIP(340)));
        pic->SetBackgroundColour(kCard);
        wxImage img = image;
        pic->Bind(wxEVT_PAINT, [pic, img, this](wxPaintEvent&) {
            wxAutoBufferedPaintDC dc(pic);
            std::unique_ptr<wxGraphicsContext> gc(wxGraphicsContext::Create(dc));
            const wxSize cs = pic->GetClientSize();
            dc.SetBackground(wxBrush(kAbyss));
            dc.Clear();
            if (!gc) return;
            gc->SetPen(*wxTRANSPARENT_PEN);
            gc->SetBrush(gc->CreateLinearGradientBrush(0, 0, 0, cs.y, kDeep, kCard));
            gc->DrawRoundedRectangle(0, 0, cs.x, cs.y, FromDIP(16));
            if (img.IsOk()) {
                wxBitmap b(img);
                const double s = std::min(1.0, std::min((cs.x - FromDIP(40)) / double(b.GetWidth()), (cs.y - FromDIP(40)) / double(b.GetHeight())));
                const double w = b.GetWidth() * s, h = b.GetHeight() * s;
                gc->DrawBitmap(b, (cs.x - w) / 2, (cs.y - h) / 2, w, h);
            }
        });
        root->Add(pic, 0, wxALL | wxEXPAND, FromDIP(18));

        auto* right = new wxBoxSizer(wxVERTICAL);
        auto* ttl = new wxStaticText(this, wxID_ANY, title);
        wxFont tf = ttl->GetFont();
        tf.SetPointSize(tf.GetPointSize() + 8);
        tf.SetWeight(wxFONTWEIGHT_BOLD);
        ttl->SetFont(tf);
        ttl->SetForegroundColour(kFoam);
        right->Add(ttl, 0, wxTOP, FromDIP(20));
        auto* st = new wxStaticText(this, wxID_ANY, sub);
        st->SetForegroundColour(kMist);
        right->Add(st, 0, wxBOTTOM, FromDIP(10));
        if (!badges.empty()) {
            auto* br = new wxBoxSizer(wxHORIZONTAL);
            for (auto& b : badges)
                br->Add(new Chip(this, b.text, b.colour), 0, wxRIGHT, FromDIP(6));
            right->Add(br, 0, wxBOTTOM, FromDIP(14));
        }
        // spec tiles, two per row
        auto* grid = new wxFlexGridSizer(2, FromDIP(8), FromDIP(8));
        grid->AddGrowableCol(0, 1);
        grid->AddGrowableCol(1, 1);
        for (auto& r : specs)
            grid->Add(spec_tile(this, r.label, r.value), 1, wxEXPAND);
        right->Add(grid, 0, wxEXPAND | wxBOTTOM, FromDIP(12));
        // connection status
        if (!conns.empty()) {
            auto* card = make_card(this);
            auto* cv   = new wxBoxSizer(wxVERTICAL);
            auto* hd   = new wxStaticText(card, wxID_ANY, PT("CONTROLE REMOTO"));
            hd->SetForegroundColour(kTide);
            wxFont hf = hd->GetFont();
            hf.SetWeight(wxFONTWEIGHT_BOLD);
            hf.SetPointSize(std::max(7, hf.GetPointSize() - 2));
            hd->SetFont(hf);
            cv->Add(hd, 0, wxALL, FromDIP(12));
            for (auto& c : conns) {
                auto* row = new wxBoxSizer(wxHORIZONTAL);
                auto* l   = new wxStaticText(card, wxID_ANY, c.label);
                l->SetForegroundColour(kFoam);
                row->Add(l, 1, wxALIGN_CENTER_VERTICAL);
                row->Add(new Chip(card, c.state, c.level >= 2 ? kOk : (c.level == 1 ? kWarn : kTide)), 0, wxALIGN_CENTER_VERTICAL);
                cv->Add(row, 0, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, FromDIP(12));
            }
            card->SetSizer(cv);
            right->Add(card, 0, wxEXPAND | wxBOTTOM, FromDIP(10));
        }
        if (!note.empty()) {
            auto* n = new wxStaticText(this, wxID_ANY, note);
            n->SetForegroundColour(kMist);
            n->Wrap(FromDIP(360));
            right->Add(n, 0, wxBOTTOM, FromDIP(12));
        }
        right->AddStretchSpacer();
        auto* btns = new wxBoxSizer(wxHORIZONTAL);
        if (!primary.empty()) {
            auto* ok = new Button(this, primary, Button::Primary);
            btns->Add(ok, 0, wxRIGHT, FromDIP(8));
            ok->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { EndModal(wxID_OK); });
        }
        auto* close = new Button(this, PT("Fechar"));
        btns->Add(close, 0);
        close->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { EndModal(wxID_CANCEL); });
        right->Add(btns, 0, wxBOTTOM, FromDIP(18));
        root->Add(right, 1, wxEXPAND | wxLEFT | wxRIGHT, FromDIP(4));
        root->AddSpacer(FromDIP(14));
        SetSizerAndFit(root);
        SetMinSize(wxSize(FromDIP(840), -1));
        Fit();
        CentreOnParent();
        if (std::getenv("PELAGIC_TOUR")) { // development tour: close by itself after the screenshot
            wxWeakRef<wxDialog> weak(this); // the timer has no owner, so it can never fire on a destroyed dialog
            auto*               t = new wxTimer();
            t->Bind(wxEVT_TIMER, [t, weak](wxTimerEvent&) {
                if (weak && weak->IsModal()) weak->EndModal(wxID_CANCEL);
                wxTheApp->CallAfter([t] { delete t; });
            });
            t->StartOnce(9000);
        }
    }
};
} // namespace

int show_details(wxWindow* parent, const wxString& title, const wxString& subtitle, const wxImage& image, const std::vector<Badge>& badges,
                 const std::vector<DetailRow>& specs, const std::vector<ConnRow>& conns, const wxString& note, const wxString& primary_label)
{
    DetailsDialog dlg(parent, title, subtitle, image, badges, specs, conns, note, primary_label);
    return dlg.ShowModal();
}

}}} // namespace Slic3r::GUI::pelagic_ui
