#include "core/types.h"

#include <array>

#include "utils/hash.h"
#include "utils/string_util.h"

namespace hc {
namespace {
constexpr std::array<std::string_view, 5> kSeverity{"info", "improvement", "warning", "error", "critical"};
constexpr std::array<std::string_view, 5> kSeverityIt{"Info", "Miglioramento", "Avviso", "Errore", "Critico"};
constexpr std::array<std::string_view, kCategoryCount> kCategory{
    "syntax", "bug", "memory", "concurrency", "architecture", "redundancy",
    "optimization", "convention", "performance", "security", "consistency"};
constexpr std::array<std::string_view, kCategoryCount> kCategoryIt{
    "Sintassi", "Bug", "Memoria", "Concorrenza", "Architettura", "Ridondanza",
    "Ottimizzazione", "Convenzioni", "Prestazioni", "Sicurezza", "Coerenza"};
constexpr std::array<std::string_view, 4> kOrigin{"static", "predictive", "clang", "ai"};
constexpr std::array<std::string_view, 6> kStatus{"new", "accepted", "rejected", "applied", "snoozed", "obsolete"};
constexpr std::array<std::string_view, 6> kStatusIt{"Nuovo", "Accettato", "Rifiutato", "Applicato", "Rimandato", "Superato"};
constexpr std::array<std::string_view, 7> kTrigger{
    "typing", "pause", "statement", "function_closed", "declaration_closed", "file_opened", "manual"};
constexpr std::array<std::string_view, 3> kDepth{"immediate", "standard", "deep"};

template <class E, std::size_t N>
std::optional<E> find(const std::array<std::string_view, N>& names, std::string_view s) noexcept {
    for (std::size_t i = 0; i < N; ++i)
        if (names[i] == s) return static_cast<E>(i);
    return std::nullopt;
}
template <class E, std::size_t N>
std::string_view name(const std::array<std::string_view, N>& names, E e) noexcept {
    const auto i = static_cast<std::size_t>(e);
    return i < N ? names[i] : std::string_view{"?"};
}
} // namespace

SnapshotPtr makeSnapshot(std::string path, std::string text, bool fromEditor, std::int64_t version) {
    auto s = std::make_shared<CodeSnapshot>();
    s->path = std::move(path);
    s->text = std::move(text);
    s->hash = util::sha256(s->text);
    s->fromEditor = fromEditor;
    s->version = version;
    return s;
}

std::string Suggestion::fingerprint() const {
    // Le regole usano il codice interessato; l'AI può riformulare il titolo, quindi conta solo il codice.
    return util::sha256(ruleId + '\x1f' + filePath + '\x1f' + functionName + '\x1f' +
                        util::collapseWhitespace(affectedCode.empty() ? title : affectedCode));
}

std::string_view toString(Severity v) noexcept { return name(kSeverity, v); }
std::string_view toString(Category v) noexcept { return name(kCategory, v); }
std::string_view toString(Origin v) noexcept { return name(kOrigin, v); }
std::string_view toString(SuggestionStatus v) noexcept { return name(kStatus, v); }
std::string_view toString(Trigger v) noexcept { return name(kTrigger, v); }
std::string_view toString(AnalysisDepth v) noexcept { return name(kDepth, v); }
std::optional<Severity> severityFromString(std::string_view s) noexcept { return find<Severity>(kSeverity, s); }
std::optional<Category> categoryFromString(std::string_view s) noexcept { return find<Category>(kCategory, s); }
std::optional<SuggestionStatus> statusFromString(std::string_view s) noexcept { return find<SuggestionStatus>(kStatus, s); }
std::optional<Origin> originFromString(std::string_view s) noexcept { return find<Origin>(kOrigin, s); }
std::optional<AnalysisDepth> depthFromString(std::string_view s) noexcept { return find<AnalysisDepth>(kDepth, s); }
std::string_view label(Severity v) noexcept { return name(kSeverityIt, v); }
std::string_view label(Category v) noexcept { return name(kCategoryIt, v); }
std::string_view label(SuggestionStatus v) noexcept { return name(kStatusIt, v); }

std::int64_t nowSeconds() noexcept {
    return std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch()).count();
}
} // namespace hc
