#include "analyzer/rules.h"

#include <algorithm>
#include <array>
#include <cctype>

#include "rule_catalog.h"
#include "rule_support.h"
#include "utils/logging.h"
#include "utils/string_util.h"

namespace hc::analyzer {
namespace detail {
namespace {
std::string format(std::string text, std::initializer_list<std::string> args) {
    int i = 0;
    for (const auto& a : args) text = util::replaceAll(std::move(text), "{" + std::to_string(i++) + "}", a);
    // Un segnaposto senza valore sparisce.
    for (; i < 6; ++i) text = util::replaceAll(std::move(text), "{" + std::to_string(i) + "}", "");
    return std::string(util::trim(text));
}
} // namespace

void Reporter::fill(Suggestion& s, std::string_view id, std::initializer_list<std::string> args) const {
    const auto& e = entry(id);
    const auto& t = options.language == "en" ? e.en : e.it;
    s.ruleId = id;
    s.title = format(t.title, args);
    s.category = e.category;
    s.severity = e.severity;
    s.origin = e.level == RuleLevel::Predictive ? Origin::Predictive : Origin::StaticRule;
    s.description = format(t.description, args);
    s.reason = format(t.reason, args);
    s.solution = format(t.solution, args);
    s.sideEffects = format(t.sideEffects, args);
    s.filePath = file.snapshot->path;
    s.snapshot = file.snapshot;
    s.detectedAt = nowSeconds();
    if (const auto* f = file.functionAt(s.line)) s.functionName = f->qualified;
}
void Reporter::reportLines(std::string_view id, int first, int last, std::initializer_list<std::string> args) {
    Suggestion s;
    s.line = first;
    s.endLine = std::max(first, last);
    s.affectedCode = std::string(util::linesOf(file.snapshot->text, s.line, s.endLine));
    fill(s, id, args);
    found.push_back(std::move(s));
}
void Reporter::report(std::string_view id, const Node& where, std::initializer_list<std::string> args, const std::string& replacement) {
    reportLines(id, where.line(), where.endLine(), args);
    if (replacement.empty()) return;
    // La patch lavora su righe intere: si sostituisce solo la parte occupata dal nodo.
    auto& s = found.back();
    const auto base = util::offsetOfLine(file.snapshot->text, s.line);
    s.alternativeCode = s.affectedCode;
    s.alternativeCode.replace(where.begin() - base, where.end() - where.begin(), replacement);
}

std::vector<Local> locals(const Node& body) {
    std::vector<Local> out;
    for (const auto& d : body.all("declaration")) {
        const std::string type = util::collapseWhitespace(d.field("type").text());
        for (std::uint32_t i = 0; i < d.count(); ++i) {
            const auto c = d.child(i);
            Local l;
            l.declaration = d;
            l.type = type;
            Node dec = c;
            if (c.is("init_declarator")) { dec = c.field("declarator"); l.value = c.field("value"); }
            l.declarator = dec;
            while (dec && !dec.is("identifier")) {
                if (dec.is("pointer_declarator")) l.pointer = true;
                else if (dec.is("reference_declarator")) l.reference = true;
                else if (dec.is("array_declarator")) l.array = true;
                else if (dec.is("function_declarator")) l.ambiguous = true;
                else { dec = {}; break; }
                auto next = dec.field("declarator");
                if (!next && !dec.named().empty()) next = dec.named().back();
                dec = next;
            }
            if (!dec || dec == d.field("type")) continue;
            l.name = dec;
            out.push_back(l);
        }
    }
    return out;
}
std::vector<Node> uses(const Node& scope, std::string_view name, std::size_t after) {
    std::vector<Node> out;
    scope.walk([&](const Node& n) {
        if (n.end() <= after) return false;
        if (n.is("identifier") && n.begin() >= after && n.text() == name) out.push_back(n);
        return true;
    });
    return out;
}
std::string callee(const Node& call, bool qualified) {
    const auto f = call.field("function");
    auto t = f.is("field_expression") ? f.field("field").text() : f.text();
    t = t.substr(0, t.find('<'));
    if (!qualified) if (const auto p = t.rfind("::"); p != std::string_view::npos) t.remove_prefix(p + 2);
    return std::string(t);
}
bool insideLoop(const Node& n, const Node& limit) {
    for (auto p = n.parent(), prev = n; p && limit.contains(p); prev = p, p = p.parent()) {
        if (p.is("lambda_expression")) return false;
        if (p.is("for_statement") || p.is("while_statement") || p.is("do_statement") || p.is("for_range_loop"))
            if (prev == p.field("body")) return true;
        if (p == limit) break;
    }
    return false;
}
bool isDereference(const Node& id) {
    const auto p = id.parent();
    if (p.is("pointer_expression")) return p.text().starts_with("*");
    if (p.is("field_expression")) return p.field("argument") == id && p.text().substr(id.text().size()).find("->") != std::string_view::npos;
    if (p.is("subscript_expression")) return p.field("argument") == id;
    return false;
}
bool heavyType(std::string_view t) {
    if (t.ends_with('*') || t.ends_with('&') || t.find("string_view") != std::string_view::npos || t.find("span") != std::string_view::npos) return false;
    if (t.starts_with("const ")) t.remove_prefix(6);
    static constexpr std::array<std::string_view, 12> heavy{"string", "wstring", "vector", "map", "unordered_map", "set", "unordered_set", "deque", "list", "function", "multimap", "array"};
    auto base = t.substr(0, t.find('<'));
    if (!base.starts_with("std::")) return false;
    base.remove_prefix(5);
    return std::find(heavy.begin(), heavy.end(), base) != heavy.end();
}
void guarded(const char* name, const std::function<void()>& f) {
    try { f(); } catch (const std::exception& e) { log::get()->error("[regole] {}: {}", name, e.what()); }
}
} // namespace detail

std::string namingStyle(std::string_view id) {
    while (!id.empty() && id.back() == '_') id.remove_suffix(1);
    for (const auto* p : {"m_", "s_", "g_", "_"}) if (id.starts_with(p)) { id.remove_prefix(std::string_view(p).size()); break; }
    if (id.size() < 2) return "";
    bool up = false, low = false, us = false;
    for (const char c : id) { const auto u = static_cast<unsigned char>(c); up |= std::isupper(u) != 0; low |= std::islower(u) != 0; us |= c == '_'; }
    if (up && !low) return id.size() > 2 ? "UPPER_CASE" : "";
    if (us) return up ? "" : "snake_case";
    if (std::isupper(static_cast<unsigned char>(id[0]))) return "PascalCase";
    return up ? "camelCase" : "";
}
std::string ConventionProfile::dominant(const std::string& kind) const {
    const auto it = naming.find(kind);
    if (it == naming.end()) return "";
    int total = 0, best = 0;
    std::string name;
    for (const auto& [style, n] : it->second) { total += n; if (n > best) { best = n; name = style; } }
    return total >= 12 && best * 5 >= total * 4 ? name : "";
}
void ConventionProfile::add(const ConventionProfile& o) {
    for (const auto& [k, m] : o.naming) for (const auto& [s, n] : m) naming[k][s] += n;
    smartPointers += o.smartPointers;
    rawNew += o.rawNew;
}
ConventionProfile measureConventions(const ParsedFile& f) {
    ConventionProfile p;
    const auto count = [&](const char* kind, std::string_view name) { if (const auto s = namingStyle(name); !s.empty()) ++p.naming[kind][s]; };
    for (const auto& c : f.classes) { count("class", c.name); for (const auto& x : c.fields) count("member", x.name); }
    for (const auto& x : f.functions) {
        if (x.name.starts_with("operator") || x.name.starts_with("~") || x.name == x.className) continue;
        count("function", x.name);
        for (const auto& a : x.parameters) count("variable", a.name);
        for (const auto& l : detail::locals(x.body)) count("variable", l.name.text());
    }
    for (const auto id : util::identifiers(f.snapshot->text)) p.smartPointers += id == "make_unique" || id == "unique_ptr" || id == "make_shared" || id == "shared_ptr";
    p.rawNew = static_cast<int>(f.root().all("new_expression").size());
    return p;
}

std::vector<Suggestion> runRules(const ParsedFile& f, const RuleOptions& o) {
    detail::Reporter r(f, o);
    detail::immediateRules(r);
    if (o.depth != AnalysisDepth::Immediate) detail::deepRules(r);
    if (o.predictive) detail::predictiveRules(r);
    return std::move(r.found);
}
std::vector<RuleInfo> ruleCatalog(const std::string& language) {
    std::vector<RuleInfo> out;
    for (const auto& e : detail::catalog()) out.push_back({e.id, detail::format((language == "en" ? e.en : e.it).title, {"…", "…", "…"}), e.category, e.severity, e.level});
    return out;
}
} // namespace hc::analyzer
