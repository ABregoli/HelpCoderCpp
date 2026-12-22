#include <algorithm>
#include <cctype>
#include <map>

#include "rule_support.h"
#include "utils/file_util.h"
#include "utils/string_util.h"

namespace hc::analyzer::detail {
namespace {
constexpr int kComplexity = 15, kNesting = 5, kLines = 80, kParameters = 6;

void functionShape(Reporter& r, const FunctionInfo& f) {
    const int lines = f.endLine - f.line + 1;
    if (f.complexity > kComplexity || f.nesting > kNesting)
        r.reportLines("high-complexity", f.line, f.line, {f.qualified, std::to_string(f.complexity), std::to_string(f.nesting), std::to_string(lines)});
    else if (lines > kLines) r.reportLines("long-function", f.line, f.line, {f.qualified, std::to_string(lines)});
    if (static_cast<int>(f.parameters.size()) > kParameters) r.reportLines("too-many-parameters", f.line, f.line, {f.qualified, std::to_string(f.parameters.size())});
    int casts = 0;
    for (const auto& c : f.body.all("call_expression")) casts += c.field("function").text().starts_with("dynamic_cast");
    if (casts >= 3) r.reportLines("type-switching", f.line, f.line, {f.qualified, std::to_string(casts)});
}
bool modified(const Node& id) {
    for (auto p = id.parent(), prev = id; p; prev = p, p = p.parent()) {
        const auto t = p.type();
        if (t == "assignment_expression") return prev == p.field("left");
        if (t == "update_expression") return true;
        if (t == "field_expression" || t == "subscript_expression" || t == "parenthesized_expression") continue;
        return false;
    }
    return false;
}
void copies(Reporter& r, const FunctionInfo& f) {
    for (const auto& p : f.parameters) {
        if (p.name.empty() || !heavyType(p.type)) continue;
        bool needed = false;
        for (const auto& u : uses(f.node, p.name)) {
            if (p.node.contains(u)) continue;
            const auto parent = u.parent();
            // Spostato, modificato, restituito o usato con un metodo non const noto: la copia serve.
            if (modified(u) || parent.is("return_statement") || parent.is("lambda_capture_specifier")) needed = true;
            if (parent.is("argument_list")) { const auto c = parent.parent(); if (c.is("call_expression") && callee(c) == "move") needed = true; if (c.is("field_initializer")) needed = true; }
            if (parent.is("field_expression") && parent.parent().is("call_expression")) {
                static const std::set<std::string_view> readOnly{"size", "empty", "begin", "end", "find", "at", "length", "c_str", "data", "front", "back", "count", "contains", "substr", "compare", "starts_with", "ends_with", "cbegin", "cend", "rfind"};
                if (!readOnly.contains(parent.field("field").text())) needed = true;
            }
        }
        if (needed) continue;
        auto type = p.type.starts_with("const ") ? p.type.substr(6) : p.type;
        // La patch riguarda solo le funzioni libere definite qui: altrove cambierebbe anche la dichiarazione.
        std::string patch;
        if (f.className.empty() && p.node.is("parameter_declaration")) patch = "const " + type + "& " + p.name;
        r.report("pass-by-value", p.node, {p.name, type}, patch);
    }
    for (const auto& l : f.body.all("for_range_loop")) {
        const auto type = util::collapseWhitespace(l.field("type").text());
        const auto d = l.field("declarator");
        if (!d.is("identifier") || !(type == "auto" || heavyType(type))) continue;
        const auto us = uses(l.field("body"), d.text());
        if (us.empty()) continue;
        // Con auto il tipo è ignoto: si segnala solo se l'uso rivela un oggetto (accesso a un membro).
        const bool object = type != "auto" || std::any_of(us.begin(), us.end(), [](const Node& u) { return u.parent().is("field_expression") && u.parent().text().find("->") == std::string_view::npos; });
        const bool changed = std::any_of(us.begin(), us.end(), [](const Node& u) { return modified(u) || (u.parent().is("argument_list") && u.parent().parent().is("call_expression") && callee(u.parent().parent()) == "move"); });
        if (object && !changed) r.reportLines("loop-copy", l.line(), l.line(), {std::string(d.text())});
    }
    for (const auto& q : f.body.all("qualified_identifier"))
        if (q.text() == "std::endl" && insideLoop(q, f.body)) r.report("endl-in-loop", q, {}, "'\\n'");
}
void exceptions(Reporter& r, const FunctionInfo& f) {
    for (const auto& c : f.body.all("catch_clause")) {
        const auto params = c.field("parameters");
        for (const auto& p : params.named()) {
            const auto type = p.field("type").text();
            const auto text = p.text();
            if (!p.is("parameter_declaration") || text.find('&') != std::string_view::npos || text.find('*') != std::string_view::npos) continue;
            if (type == "int" || type == "char" || type.empty()) continue;
            const auto name = p.field("declarator").text();
            r.report("catch-by-value", p, {std::string(text)}, "const " + std::string(type) + "&" + (name.empty() ? "" : " " + std::string(name)));
        }
        const auto body = c.field("body");
        if (body && body.named().empty()) r.report("empty-catch", c, {});  // un commento conta come spiegazione
    }
    if (f.name.starts_with("~"))
        for (const auto& t : f.body.all("throw_statement")) if (!t.ancestor("try_statement") || !f.body.contains(t.ancestor("try_statement"))) r.report("throwing-destructor", t, {f.qualified});
}
void threads(Reporter& r, const FunctionInfo& f) {
    const auto ls = locals(f.body);
    std::map<std::string, std::string> types;
    for (const auto& l : ls) types[std::string(l.name.text())] = l.type;
    for (const auto& l : ls) {
        if (l.type != "std::thread" || l.reference || l.pointer) continue;
        const std::string name(l.name.text());
        const auto us = uses(f.body, name, l.declaration.end());
        bool handled = !l.value && l.declaration.text().find('(') == std::string_view::npos && l.declaration.text().find('{') == std::string_view::npos;
        for (const auto& u : us) {
            const auto p = u.parent();
            handled |= p.is("field_expression") && (p.field("field").text() == "join" || p.field("field").text() == "detach");
            handled |= p.is("argument_list") || p.is("return_statement");
        }
        if (!handled) r.report("thread-not-joined", l.declaration, {name});
    }
    for (const auto& c : f.body.all("call_expression")) {
        const auto fn = c.field("function");
        if (!fn.is("field_expression")) continue;
        const auto method = fn.field("field").text();
        const std::string object(fn.field("argument").text());
        if (method == "detach" && (types[object] == "std::thread" || fn.field("argument").text().find("thread") != std::string_view::npos)) r.report("thread-detach", c, {object});
        const auto low = util::toLower(object);
        if (method == "lock" && c.field("arguments").named().empty() && fn.text().find("->") == std::string_view::npos && (low.find("mutex") != std::string::npos || low.find("mtx") != std::string::npos || types[object].find("mutex") != std::string::npos)) {
            const auto owner = types[object];
            if (owner.find("lock") == std::string::npos) r.report("manual-lock", c, {object});
        }
    }
    // Lambda passata a un thread che modifica una variabile catturata per riferimento.
    for (const auto& lam : f.body.all("lambda_expression")) {
        const auto cap = lam.field("captures").text();
        if (cap.find('&') == std::string_view::npos) continue;
        std::string starter;
        for (auto p = lam.parent(); p && f.body.contains(p); p = p.parent()) {
            if (p.is("call_expression")) { starter = std::string(p.field("function").text()); break; }
            if (p.is("declaration")) { starter = std::string(p.field("type").text()); break; }
        }
        const bool pool = starter.ends_with("emplace_back") && std::any_of(types.begin(), types.end(), [&](const auto& t) { return t.second.find("thread") != std::string::npos && starter.starts_with(t.first); });
        if (starter != "std::thread" && starter != "std::jthread" && starter != "std::async" && !pool) continue;
        const auto body = lam.field("body");
        const auto text = body.text();
        if (text.find("lock") != std::string_view::npos) continue;
        std::set<std::string> inner, reported;
        for (const auto& l : locals(body)) inner.insert(std::string(l.name.text()));
        body.walk([&](const Node& n) {
            if (!n.is("identifier") || !modified(n)) return true;
            const std::string name(n.text());
            const auto t = types.find(name);
            if (inner.contains(name) || t == types.end() || t->second.find("atomic") != std::string::npos || reported.contains(name)) return true;
            // Un elemento distinto per thread (v[i] = …) è un uso legittimo.
            if (n.parent().is("subscript_expression")) return true;
            reported.insert(name);
            r.report("data-race", n.parent(), {name});
            return true;
        });
    }
}
void classes(Reporter& r) {
    for (const auto& c : r.file.classes) {
        if (c.methods > 25 || c.fields.size() > 20 || (c.methods > 15 && c.fields.size() > 12)) r.reportLines("god-class", c.line, c.line, {c.name, std::to_string(c.methods), std::to_string(c.fields.size())});
        if (c.pureVirtual > 12) r.reportLines("fat-interface", c.line, c.line, {c.name, std::to_string(c.pureVirtual)});
        // Con una base il distruttore può essere già virtuale: non si può sapere dal solo file.
        if (c.virtualMethods > 0 && !c.virtualDestructor && !c.finalClass && c.bases.empty()) r.reportLines("missing-virtual-destructor", c.line, c.line, {c.name});
        if (c.hasDestructor && !c.hasCopyControl) {
            for (const auto& f : r.file.functions) {
                if (f.className != c.name || !f.name.starts_with("~")) continue;
                bool releases = !f.body.all("delete_expression").empty();
                for (const auto& call : f.calls) releases |= call == "free" || call == "fclose" || call == "CloseHandle" || call == "closesocket";
                const bool nonCopyableBase = std::any_of(c.bases.begin(), c.bases.end(), [](const auto& b) { return util::toLower(b).find("noncopyable") != std::string::npos; });
                if (releases && !nonCopyableBase) r.reportLines("rule-of-five", c.line, c.line, {c.name});
            }
        }
    }
}
std::string convert(std::string_view id, const std::string& style) {
    std::string prefix, suffix;
    for (const auto* p : {"m_", "s_", "g_"}) if (id.starts_with(p)) { prefix = p; id.remove_prefix(2); break; }
    if (id.ends_with('_')) { suffix = "_"; id.remove_suffix(1); }
    auto words = util::identifierWords(id);
    std::string out;
    for (std::size_t i = 0; i < words.size(); ++i) {
        auto w = words[i];
        if (style == "snake_case" && i) out += '_';
        if (style == "PascalCase" || (style == "camelCase" && i)) w[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(w[0])));
        out += w;
    }
    return prefix + out + suffix;
}
void conventions(Reporter& r) {
    const auto* p = r.options.conventions;
    if (!p) return;
    const auto check = [&](const char* kind, std::string_view name, int line) {
        const auto want = p->dominant(kind), have = namingStyle(name);
        if (want.empty() || have.empty() || have == want || want == "UPPER_CASE" || have == "UPPER_CASE") return;
        r.reportLines("naming-convention", line, line, {std::string(name), have, want, convert(name, want)});
    };
    for (const auto& c : r.file.classes) { check("class", c.name, c.line); for (const auto& f : c.fields) check("member", f.name, f.line); }
    for (const auto& f : r.file.functions)
        if (!f.name.starts_with("operator") && !f.name.starts_with("~") && f.name != f.className && f.name != "main" && f.name != "WinMain") check("function", f.name, f.line);
    if (p->smartPointers >= 10 && p->smartPointers >= 4 * p->rawNew)
        for (const auto& n : r.file.root().all("new_expression")) {
            // Già dentro uno smart pointer, con placement, o segnalato dalle regole sulla memoria.
            const auto call = n.ancestor("call_expression");
            if (n.field("placement") || (call && (callee(call) == "reset" || callee(call).find("_ptr") != std::string::npos)) || n.parent().text().find("_ptr") != std::string_view::npos) continue;
            const bool known = std::any_of(r.found.begin(), r.found.end(), [&](const Suggestion& s) { return s.line == n.line() && (s.ruleId == "raw-new" || s.ruleId == "memory-leak"); });
            if (!known) r.report("inconsistent-ownership", n, {std::to_string(p->smartPointers)});
        }
}
void wholeFile(Reporter& r) {
    const auto n = std::count_if(r.file.includes.begin(), r.file.includes.end(), [](const auto& i) { return !i.system; });
    if (n > 20) r.reportLines("too-many-includes", r.file.includes.front().line, r.file.includes.front().line, {std::to_string(n)});
    Node print, stream, logger;
    for (const auto& c : r.file.root().all("call_expression")) {
        const auto name = callee(c, true);
        if ((name == "printf" || name == "std::printf") && !print) print = c;
        if (name.starts_with("spdlog::") && !logger) logger = c;
    }
    for (const auto& q : r.file.root().all("qualified_identifier")) if (q.text() == "std::cout" && !stream) stream = q;
    if (print && (stream || logger)) r.report("mixed-output", print, {"printf", logger ? "spdlog" : "std::cout"});
    std::map<std::string, const FunctionInfo*> bodies;
    for (const auto& f : r.file.functions) {
        if (f.bodyHash.empty()) continue;
        const auto [it, fresh] = bodies.emplace(f.bodyHash, &f);
        if (!fresh) r.reportLines("duplicate-code", f.line, f.line, {f.qualified, it->second->qualified, (r.options.language == "en" ? "line " : "riga ") + std::to_string(it->second->line)});
    }
}
} // namespace

void deepRules(Reporter& r) {
    for (const auto& f : r.file.functions) {
        guarded("functionShape", [&] { functionShape(r, f); });
        guarded("copies", [&] { copies(r, f); });
        guarded("exceptions", [&] { exceptions(r, f); });
        guarded("threads", [&] { threads(r, f); });
    }
    guarded("classes", [&] { classes(r); });
    guarded("wholeFile", [&] { wholeFile(r); });
    guarded("conventions", [&] { conventions(r); });
}

namespace {
/// Crescita costante: almeno tre misure, mai in calo, con un aumento complessivo significativo.
bool growing(std::vector<int> v, int now, int floor, double factor, std::string& trend) {
    if (v.empty() || v.back() != now) v.push_back(now);
    if (v.size() > 5) v.erase(v.begin(), v.end() - 5);
    if (v.size() < 3 || now < floor || !std::is_sorted(v.begin(), v.end()) || now < factor * v.front()) return false;
    std::vector<std::string> s;
    for (const int x : v) s.push_back(std::to_string(x));
    trend = util::join(s, " → ");
    return true;
}
} // namespace

void predictiveRules(Reporter& r) {
    std::string trend;
    for (const auto& f : r.file.functions) {
        guarded("trend", [&] {
            if (r.options.history && f.complexity <= kComplexity && growing(r.options.history(f.qualified, "complexity"), f.complexity, 9, 1.5, trend))
                r.reportLines("growing-complexity", f.line, f.line, {f.qualified, trend});
        });
        guarded("earlyExit", [&] {
            for (const auto& l : locals(f.body)) {
                if (!l.value || !l.value.is("new_expression")) continue;
                const auto name = l.name.text();
                Node last;
                for (const auto& d : f.body.all("delete_expression")) if (!d.named().empty() && d.named().back().text() == name) last = d;
                if (!last) continue;
                for (const auto* type : {"return_statement", "throw_statement"})
                    for (const auto& e : f.body.all(type)) {
                        if (e.begin() < l.declaration.end() || e.begin() > last.begin() || e.ancestor("lambda_expression") || !uses(e, name).empty()) continue;
                        // Un delete nello stesso blocco copre quel percorso.
                        bool covered = false;
                        for (const auto& d : e.parent().all("delete_expression")) covered |= !d.named().empty() && d.named().back().text() == name && d.begin() < e.begin();
                        if (!covered) { r.report("leak-on-early-exit", l.declaration, {std::string(name), std::to_string(e.line())}); return; }
                    }
            }
        });
        guarded("costs", [&] {
            for (const auto& c : f.body.all("call_expression")) {
                if (!insideLoop(c, f.body)) continue;
                if (callee(c, true) == "std::find") r.report("linear-search-in-loop", c, {});
                const auto fn = c.field("function");
                if (fn.is("field_expression") && fn.field("field").text() == "erase") {
                    const auto args = c.field("arguments").named();
                    const std::string object(fn.field("argument").text());
                    if (args.size() == 1 && util::collapseWhitespace(args[0].text()) == object + ".begin()") r.report("erase-front", c, {object});
                }
            }
        });
    }
    for (const auto& c : r.file.classes)
        guarded("classTrend", [&] {
            if (r.options.history && c.methods <= 25 && growing(r.options.history(c.qualified, "methods"), c.methods, 12, 1.4, trend)) r.reportLines("growing-class", c.line, c.line, {c.name, trend});
        });
}
} // namespace hc::analyzer::detail
