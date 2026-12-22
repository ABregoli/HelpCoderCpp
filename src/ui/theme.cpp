#include "ui/theme.h"

#include <algorithm>
#include <cstdio>
#include <map>
#include <set>
#include <memory>
#include <tuple>

#include <FL/Fl.H>
#include <FL/Fl_SVG_Image.H>
#include <FL/Fl_Tooltip.H>
#include <nlohmann/json.hpp>

#include "utils/file_util.h"
#include "utils/logging.h"
#include "utils/string_util.h"

namespace hc::ui {
namespace {
using nlohmann::json;
struct State {
    Theme theme;
    std::filesystem::path resources;
    std::map<std::tuple<int, Fl_Color, int>, std::unique_ptr<Fl_SVG_Image>> icons;
};
State& state() {
    static State s;
    return s;
}
Fl_Color parse(const json& j, const char* key, unsigned fallback) {
    unsigned rgb = fallback;
    if (const auto it = j.find(key); it != j.end() && it->is_string()) {
        const auto s = it->get<std::string>();
        if (s.size() == 7 && s[0] == '#') {
            try { rgb = static_cast<unsigned>(std::stoul(s.substr(1), nullptr, 16)); } catch (const std::exception&) { rgb = fallback; }
        }
    }
    return fl_rgb_color(static_cast<uchar>(rgb >> 16), static_cast<uchar>(rgb >> 8), static_cast<uchar>(rgb));
}
json load(const std::filesystem::path& p) {
    const auto text = util::readFile(p);
    auto j = text ? json::parse(*text, nullptr, false) : json::object();
    if (!text || !j.is_object()) {
        log::get()->warn("tema non leggibile: {}", util::fromPath(p));
        return json::object();
    }
    return j;
}
void setColor(Fl_Color slot, Fl_Color c) {
    uchar r, g, b;
    Fl::get_color(c, r, g, b);
    Fl::set_color(slot, r, g, b);
}
} // namespace

const Theme& theme() { return state().theme; }

std::filesystem::path findResources() {
    const auto exe = util::executableDir();
    std::error_code ec;
    for (auto dir = exe; !dir.empty(); dir = dir.parent_path()) {
        if (std::filesystem::is_directory(dir / "resources" / "themes", ec)) return dir / "resources";
        if (dir == dir.parent_path()) break;
    }
#ifdef HC_SOURCE_RESOURCES
    return util::toPath(HC_SOURCE_RESOURCES);
#else
    return exe / "resources";
#endif
}

void loadTheme(const std::filesystem::path& resources, const std::string& name) {
    auto& s = state();
    s.resources = resources;
    s.icons.clear();
    const bool dark = name != "light";
    const auto j = load(resources / "themes" / (dark ? "dark.json" : "light.json"));
    const auto pick = [dark](unsigned d, unsigned l) { return dark ? d : l; };
    Theme t;
    t.dark = dark;
    t.background = parse(j, "background", pick(0x202020, 0xf3f3f3));
    t.surface = parse(j, "surface", pick(0x2b2b2b, 0xffffff));
    t.raised = parse(j, "raised", pick(0x363636, 0xeaeaea));
    t.border = parse(j, "border", pick(0x434343, 0xd0d0d0));
    t.text = parse(j, "text", pick(0xf3f3f3, 0x1b1b1b));
    t.muted = parse(j, "muted", pick(0xadadad, 0x5d5d5d));
    t.accent = parse(j, "accent", pick(0x4cc2ff, 0x005fb8));
    t.onAccent = parse(j, "onAccent", pick(0x00202e, 0xffffff));
    t.severity[0] = parse(j, "info", pick(0x8ab4f8, 0x2b63b8));
    t.severity[1] = parse(j, "improvement", pick(0x6ccb8a, 0x1a7f43));
    t.severity[2] = parse(j, "warning", pick(0xf2c14e, 0x8a5a00));
    t.severity[3] = parse(j, "error", pick(0xff8a80, 0xc42b1c));
    t.severity[4] = parse(j, "critical", pick(0xff5c5c, 0xa00018));
    t.added = parse(j, "added", pick(0x1f4a2e, 0xd3f0dc));
    t.removed = parse(j, "removed", pick(0x5a2626, 0xfbdcd9));
    t.modified = parse(j, "modified", pick(0x4d431c, 0xfbf0c4));
    t.code = parse(j, "code", pick(0x1b1b1b, 0xfbfbfb));

    const auto st = load(resources / "styles" / "default.json");
    t.textSize = std::clamp(st.value("textSize", 13), 9, 28);
    t.smallSize = std::clamp(st.value("smallSize", 11), 8, 24);
    t.titleSize = std::clamp(st.value("titleSize", 16), 10, 36);
    t.radius = std::clamp(st.value("radius", 6), 0, 14);
#ifdef _WIN32
    const auto ui = st.value("uiFont", std::string("Segoe UI"));
    const auto code = st.value("codeFont", std::string("Consolas"));
#else
    const auto ui = st.value("fallbackUiFont", std::string("Sans"));
    const auto code = st.value("fallbackCodeFont", std::string("Monospace"));
#endif
    // Prefisso di stile richiesto da FLTK: ' ' normale, 'B' grassetto. FLTK conserva il puntatore e
    // legge ancora quello vecchio durante la sostituzione, perciò i nomi non vengono mai liberati.
    static std::set<std::string> names;
    const auto keep = [](std::string n) { return names.insert(std::move(n)).first->c_str(); };
    Fl::set_font(kFont, keep(" " + ui));
    Fl::set_font(kBold, keep("B" + ui));
    Fl::set_font(kCode, keep(" " + code));
    s.theme = t;

    Fl::scheme("gtk+");
    uchar r, g, b;
    Fl::get_color(t.surface, r, g, b); Fl::background(r, g, b);
    Fl::get_color(t.code, r, g, b); Fl::background2(r, g, b);
    Fl::get_color(t.text, r, g, b); Fl::foreground(r, g, b);
    setColor(FL_SELECTION_COLOR, t.accent);
    setColor(FL_INACTIVE_COLOR, t.muted);
    FL_NORMAL_SIZE = t.textSize;
    Fl_Tooltip::color(t.raised);
    Fl_Tooltip::textcolor(t.text);
}

Fl_Image* categoryIcon(Category c, Fl_Color color, int size) {
    auto& s = state();
    auto& slot = s.icons[{static_cast<int>(c), color, size}];
    if (!slot) {
        auto svg = util::readFile(s.resources / "icons" / (std::string(toString(c)) + ".svg"));
        if (!svg) return nullptr;
        uchar r, g, b;
        Fl::get_color(color, r, g, b);
        char hex[8];
        std::snprintf(hex, sizeof hex, "#%02x%02x%02x", r, g, b);
        const auto text = util::replaceAll(*svg, "#ffffff", hex);
        slot = std::make_unique<Fl_SVG_Image>(nullptr, text.c_str());
        slot->proportional = 1;
        slot->resize(size, size);
    }
    return slot->fail() ? nullptr : slot.get();
}
} // namespace hc::ui
