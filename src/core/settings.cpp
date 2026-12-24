#include "core/settings.h"

#include <algorithm>

#include <nlohmann/json.hpp>

#include "utils/file_util.h"

namespace hc {
using nlohmann::json;
namespace {
constexpr std::array<std::string_view, 3> kModes{"full", "compact", "mini"};
constexpr std::array<std::string_view, 5> kDocks{"none", "left", "right", "top", "bottom"};

/// Lettura tollerante: ignora le chiavi assenti o di tipo diverso.
template <class T>
void get(const json& j, const char* key, T& out) {
    const auto it = j.find(key);
    if (it == j.end()) return;
    try { out = it->get<T>(); } catch (const json::exception&) { /* resta il default */ }
}
template <class E, std::size_t N>
void getEnum(const json& j, const char* key, const std::array<std::string_view, N>& names, E& out) {
    std::string s;
    get(j, key, s);
    const auto it = std::find(names.begin(), names.end(), s);
    if (it != names.end()) out = static_cast<E>(it - names.begin());
}
} // namespace

std::string_view toString(ModelTier t) noexcept {
    switch (t) {
        case ModelTier::Fast: return "fast";
        case ModelTier::Medium: return "medium";
        case ModelTier::Advanced: return "advanced";
        case ModelTier::Embedding: return "embedding";
    }
    return "?";
}

std::string ModelSettings::model(ModelTier t) const {
    if (inProcess()) return t == ModelTier::Embedding ? std::string{} : util::fromPath(util::toPath(llamaModel).stem());
    if (external()) switch (t) {
        case ModelTier::Fast: return externalFast;
        case ModelTier::Medium: return externalMedium;
        case ModelTier::Advanced: return externalAdvanced;
        case ModelTier::Embedding: return {};
    }
    switch (t) {
        case ModelTier::Fast: return fast;
        case ModelTier::Medium: return medium;
        case ModelTier::Advanced: return advanced;
        case ModelTier::Embedding: break;
    }
    return embedding;
}

std::string ModelSettings::url() const {
    const auto it = urls.find(backend);
    return it == urls.end() ? std::string{} : it->second;
}

void Settings::clamp() {
    debounceMs = std::clamp(debounceMs, 100, 30000);
    typingIntervalMs = std::clamp(typingIntervalMs, 500, 60000);
    pollIntervalMs = std::clamp(pollIntervalMs, 200, 10000);
    verbosity = std::clamp(verbosity, 0, 2);
    if (editorPort != 0) editorPort = std::clamp(editorPort, 1024, 65535);  // 0: porta scelta dal sistema
    if (language != "it" && language != "en") language = "it";
    models.temperature = std::clamp(models.temperature, 0.0, 2.0);
    models.contextSize = std::clamp(models.contextSize, 2048, 262144);
    models.maxOutputTokens = std::clamp(models.maxOutputTokens, 128, models.contextSize / 2);
    models.timeoutSeconds = std::clamp(models.timeoutSeconds, 5, 3600);
    window.w = std::max(window.w, 380);
    window.h = std::max(window.h, 320);
    window.sideWidth = std::clamp(window.sideWidth, 300, 1200);
    window.bottomHeight = std::clamp(window.bottomHeight, 110, 900);
    if (window.theme != "dark" && window.theme != "light") window.theme = "dark";
}

SettingsStore::SettingsStore(std::filesystem::path dir) : dir_(std::move(dir)) {}

Settings SettingsStore::load() {
    Settings s;
    warnings_.clear();
    const auto read = [&](const char* name) -> json {
        const auto file = dir_ / name;
        const auto text = util::readFile(file);
        if (!text) return json::object();
        auto j = json::parse(*text, nullptr, false, true);
        if (j.is_object()) return j;
        auto bak = file;
        bak += ".bak";
        std::error_code ec;
        std::filesystem::rename(file, bak, ec);
        warnings_.push_back(std::string(name) + " non è un JSON valido: uso i valori predefiniti, originale in " + util::fromPath(bak));
        return json::object();
    };

    const auto j = read("settings.json");
    get(j, "lastProject", s.lastProject);
    if (const auto a = j.value("analysis", json::object()); a.is_object()) {
        get(a, "whileTyping", s.analyzeWhileTyping);
        get(a, "onPause", s.analyzeOnPause);
        get(a, "onFunctionClosed", s.analyzeOnFunctionClosed);
        get(a, "debounceMs", s.debounceMs);
        get(a, "typingIntervalMs", s.typingIntervalMs);
        get(a, "pollIntervalMs", s.pollIntervalMs);
        std::string depth;
        get(a, "depth", depth);
        if (auto d = depthFromString(depth)) s.depth = *d;
        get(a, "predictive", s.predictive);
        get(a, "ai", s.aiEnabled);
        get(a, "clangTidy", s.clangTidyEnabled);
        get(a, "clangTidyPath", s.clangTidyPath);
        get(a, "clangTidyChecks", s.clangTidyChecks);
        get(a, "verbosity", s.verbosity);
        get(a, "excludedDirs", s.excludedDirs);
        get(a, "excludedFiles", s.excludedFiles);
        get(a, "language", s.language);
        if (const auto c = a.value("categories", json::object()); c.is_object())
            for (int i = 0; i < kCategoryCount; ++i)
                get(c, std::string(toString(static_cast<Category>(i))).c_str(), s.categories[static_cast<std::size_t>(i)]);
    }
    if (const auto l = j.value("learning", json::object()); l.is_object()) {
        get(l, "enabled", s.learningEnabled);
        get(l, "rememberPreferences", s.rememberPreferences);
        get(l, "excludedProjects", s.learningExcludedProjects);
    }
    if (const auto n = j.value("network", json::object()); n.is_object()) {
        get(n, "enabled", s.networkEnabled);
        get(n, "editorServer", s.editorServerEnabled);
        get(n, "editorPort", s.editorPort);
        get(n, "inlineSuggestions", s.inlineSuggestions);
        get(n, "realtimeCode", s.realtimeCode);
    }
    get(j, "logLevel", s.logLevel);
    if (const auto w = j.value("window", json::object()); w.is_object()) {
        auto& o = s.window;
        get(w, "x", o.x); get(w, "y", o.y); get(w, "w", o.w); get(w, "h", o.h);
        get(w, "monitor", o.monitor);
        getEnum(w, "mode", kModes, o.mode);
        getEnum(w, "dock", kDocks, o.dock);
        get(w, "alwaysOnTop", o.alwaysOnTop);
        get(w, "closeToTray", o.closeToTray);
        get(w, "sideWidth", o.sideWidth);
        get(w, "bottomHeight", o.bottomHeight);
        get(w, "theme", o.theme);
    }

    const auto m = read("models.json");
    auto& o = s.models;
    get(m, "backend", o.backend);
    std::map<std::string, std::string> urls;
    get(m, "urls", urls);
    for (auto& [k, v] : urls) o.urls[k] = v;
    if (const auto t = m.value("models", json::object()); t.is_object()) {
        get(t, "fast", o.fast); get(t, "medium", o.medium);
        get(t, "advanced", o.advanced); get(t, "embedding", o.embedding);
    }
    if (const auto l = m.value("llama", json::object()); l.is_object()) { get(l, "model", o.llamaModel); get(l, "device", o.llamaDevice); }
    if (const auto e = m.value("external", json::object()); e.is_object()) {
        get(e, "fast", o.externalFast); get(e, "medium", o.externalMedium); get(e, "advanced", o.externalAdvanced);
        get(e, "approvedUrl", o.externalApproved);
    }
    get(m, "temperature", o.temperature);
    get(m, "contextSize", o.contextSize);
    get(m, "maxOutputTokens", o.maxOutputTokens);
    get(m, "timeoutSeconds", o.timeoutSeconds);
    s.clamp();
    return s;
}

void SettingsStore::save(const Settings& s) const {
    json cats = json::object();
    for (int i = 0; i < kCategoryCount; ++i) cats[std::string(toString(static_cast<Category>(i)))] = s.categories[static_cast<std::size_t>(i)];
    const auto& w = s.window;
    const json j{
        {"lastProject", s.lastProject},
        {"analysis", {{"whileTyping", s.analyzeWhileTyping}, {"onPause", s.analyzeOnPause}, {"onFunctionClosed", s.analyzeOnFunctionClosed},
                      {"debounceMs", s.debounceMs}, {"typingIntervalMs", s.typingIntervalMs}, {"pollIntervalMs", s.pollIntervalMs},
                      {"depth", toString(s.depth)}, {"predictive", s.predictive}, {"ai", s.aiEnabled}, {"clangTidy", s.clangTidyEnabled},
                      {"clangTidyPath", s.clangTidyPath}, {"clangTidyChecks", s.clangTidyChecks}, {"verbosity", s.verbosity},
                      {"categories", cats}, {"excludedDirs", s.excludedDirs}, {"excludedFiles", s.excludedFiles}, {"language", s.language}}},
        {"learning", {{"enabled", s.learningEnabled}, {"rememberPreferences", s.rememberPreferences}, {"excludedProjects", s.learningExcludedProjects}}},
        {"network", {{"enabled", s.networkEnabled}, {"editorServer", s.editorServerEnabled}, {"editorPort", s.editorPort}, {"inlineSuggestions", s.inlineSuggestions}, {"realtimeCode", s.realtimeCode}}},
        {"logLevel", s.logLevel},
        {"window", {{"x", w.x}, {"y", w.y}, {"w", w.w}, {"h", w.h}, {"monitor", w.monitor},
                    {"mode", kModes[static_cast<std::size_t>(w.mode)]}, {"dock", kDocks[static_cast<std::size_t>(w.dock)]},
                    {"alwaysOnTop", w.alwaysOnTop}, {"closeToTray", w.closeToTray}, {"sideWidth", w.sideWidth},
                    {"bottomHeight", w.bottomHeight}, {"theme", w.theme}}}};
    const auto& m = s.models;
    const json k{{"backend", m.backend}, {"urls", m.urls},
                 {"models", {{"fast", m.fast}, {"medium", m.medium}, {"advanced", m.advanced}, {"embedding", m.embedding}}},
                 {"llama", {{"model", m.llamaModel}, {"device", m.llamaDevice}}},
                 {"external", {{"fast", m.externalFast}, {"medium", m.externalMedium}, {"advanced", m.externalAdvanced}, {"approvedUrl", m.externalApproved}}},
                 {"temperature", m.temperature}, {"contextSize", m.contextSize},
                 {"maxOutputTokens", m.maxOutputTokens}, {"timeoutSeconds", m.timeoutSeconds}};
    util::writeFileAtomic(dir_ / "settings.json", j.dump(2) + "\n");
    util::writeFileAtomic(dir_ / "models.json", k.dump(2) + "\n");
}
} // namespace hc
