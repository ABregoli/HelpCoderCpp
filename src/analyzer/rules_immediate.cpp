#include <algorithm>
#include <array>
#include <charconv>
#include <optional>

#include "rule_support.h"
#include "utils/string_util.h"

namespace hc::analyzer::detail {
namespace {
bool it(const Reporter& r) { return r.options.language != "en"; }
std::optional<long long> number(std::string_view s) {
    long long v = 0;
    while (!s.empty() && std::string_view("uUlL").find(s.back()) != std::string_view::npos) s.remove_suffix(1);
    const auto [end, ec] = std::from_chars(s.data(), s.data() + s.size(), v);
    return ec == std::errc{} && end == s.data() + s.size() && !s.empty() ? std::optional(v) : std::nullopt;
}
bool isNull(const Node& v) { return v && (v.is("null") || v.text() == "nullptr" || v.text() == "NULL" || v.text() == "0"); }
Node unparen(Node n) { while (n.is("parenthesized_expression") && !n.named().empty()) n = n.named().front(); return n; }
/// Il puntatore esce dalla funzione: restituito, assegnato altrove, passato o catturato.
bool escapes(const Node& id) {
    for (auto p = id.parent(), prev = id; p; prev = p, p = p.parent()) {
        const auto t = p.type();
        if (t == "return_statement" || t == "co_return_statement" || t == "throw_statement") return !isDereference(id);
        if (t == "argument_list" || t == "initializer_list" || t == "lambda_capture_specifier" || t == "init_declarator") return !isDereference(id);
        if (t == "assignment_expression") return prev == p.field("right") && !isDereference(id);
        if (t == "delete_expression" || t.ends_with("_statement") || t == "compound_statement" || t == "condition_clause") return false;
        if (t == "field_expression" || t == "subscript_expression") return false;
    }
    return false;
}
std::vector<Node> deletesOf(const Node& body, std::string_view name) {
    std::vector<Node> out;
    for (const auto& d : body.all("delete_expression")) if (!d.named().empty() && unparen(d.named().back()).text() == name) out.push_back(d);
    return out;
}
bool inLambda(const Node& n, const Node& limit) { const auto l = n.ancestor("lambda_expression"); return l && limit.contains(l); }

void syntax(Reporter& r) {
    for (const auto& p : r.file.syntaxProblems)
        r.reportLines("syntax-error", p.line, p.endLine, {p.expected.empty() ? "" : (it(r) ? "Manca \"" : "Missing \"") + p.expected + "\"."});
}
void unused(Reporter& r, const FunctionInfo& f) {
    static constexpr std::array<std::string_view, 16> simple{"int", "unsigned", "unsigned int", "long", "long long", "short", "char", "bool", "float", "double", "size_t", "std::size_t", "auto", "std::string", "std::vector<int>", "uint32_t"};
    for (const auto& l : locals(f.body)) {
        // I tipi con distruttore possono servire solo per la loro durata (lock, guardie): non si segnalano.
        if (!l.pointer && std::find(simple.begin(), simple.end(), l.type) == simple.end()) continue;
        if (l.declaration.text().find("maybe_unused") != std::string_view::npos || l.name.text().starts_with("_") || l.ambiguous) continue;
        if (l.type == "auto" && l.value && l.value.is("call_expression")) continue;  // potrebbe essere una guardia
        if (uses(f.body, l.name.text()).size() > 1 || f.body.hasError()) continue;
        r.report("unused-variable", l.declaration, {std::string(l.name.text())});
    }
}
void pointers(Reporter& r, const FunctionInfo& f) {
    static constexpr std::array<std::string_view, 5> mayFail{"malloc", "calloc", "realloc", "fopen", "getenv"};
    for (const auto& l : locals(f.body)) {
        if (!l.value) continue;
        const auto v = unparen(l.value);
        std::string source;
        const bool null = l.pointer && isNull(v);
        if (!null) {
            Node call = v;
            if (v.is("cast_expression")) call = v.field("value");
            if (call.is("call_expression")) {
                const auto name = callee(call);
                const bool cast = call.field("function").text().starts_with("dynamic_cast") && call.field("function").text().find('*') != std::string_view::npos;
                if (cast) source = "dynamic_cast";
                else if (std::find(mayFail.begin(), mayFail.end(), name) != mayFail.end()) source = name + "()";
            }
            if (source.empty()) continue;
        }
        const auto us = uses(f.body, l.name.text(), l.declaration.end());
        if (us.empty() || !isDereference(us.front()) || inLambda(us.front(), f.body)) continue;
        // Un uso nel primo operando di sizeof non viene valutato.
        if (us.front().ancestor("sizeof_expression")) continue;
        const std::string name(l.name.text());
        if (null) {
            // Se l'uso è dentro un ciclo il puntatore può essere assegnato più avanti nel testo.
            if (insideLoop(us.front(), f.body)) continue;
            r.report("null-dereference", us.front().parent(), {name});
        } else r.report("unchecked-pointer", us.front().parent(), {name, source});
    }
}
void bounds(Reporter& r, const FunctionInfo& f) {
    for (const auto& l : locals(f.body)) {
        if (!l.array || !l.declarator.is("array_declarator")) continue;
        const auto size = number(l.declarator.field("size").text());
        if (!size) continue;
        const std::string name(l.name.text());
        for (const auto& u : uses(f.body, name, l.declaration.end())) {
            const auto s = u.parent();
            if (!s.is("subscript_expression") || !(s.field("argument") == u)) continue;
            const auto args = s.field("indices").named();
            if (args.size() != 1) continue;
            if (const auto i = number(args[0].text()); i && *i >= *size && !s.parent().is("pointer_expression"))
                r.report("out-of-bounds", s, {name, std::to_string(*size), std::to_string(*i)});
        }
    }
    for (const auto& loop : f.body.all("for_statement")) {
        const auto c = loop.field("condition");
        if (!c.is("binary_expression") || c.field("operator").text() != "<=") continue;
        const auto index = c.field("left").text();
        const auto right = c.field("right");
        std::string container;
        if (right.is("call_expression") && right.field("function").is("field_expression") && (callee(right) == "size" || callee(right) == "length"))
            container = right.field("function").field("argument").text();
        else if (const auto n = number(right.text()))
            for (const auto& l : locals(f.body)) if (l.array && number(l.declarator.field("size").text()) == n) container = l.name.text();
        if (container.empty()) continue;
        for (const auto& s : loop.field("body").all("subscript_expression")) {
            const auto args = s.field("indices").named();
            if (s.field("argument").text() == container && args.size() == 1 && args[0].text() == index) {
                r.report("off-by-one-loop", c, {container, std::string(c.text())}, std::string(index) + " < " + std::string(right.text()));
                break;
            }
        }
    }
}
void ownership(Reporter& r, const FunctionInfo& f) {
    static constexpr std::array<std::pair<std::string_view, std::string_view>, 4> resources{{{"fopen", "fclose"}, {"CreateFileW", "CloseHandle"}, {"CreateFileA", "CloseHandle"}, {"socket", "close"}}};
    for (const auto& l : locals(f.body)) {
        if (!l.value) continue;
        const std::string name(l.name.text());
        const auto v = unparen(l.value);
        const auto us = uses(f.body, name, l.declaration.end());
        const bool leaves = std::any_of(us.begin(), us.end(), escapes);
        if (v.is("new_expression") && (l.pointer || l.type == "auto")) {
            const bool array = v.text().find('[') != std::string_view::npos && v.field("declarator").is("new_declarator");
            const auto dels = deletesOf(f.body, name);
            if (v.field("placement")) continue;
            if (dels.empty()) { if (!leaves) r.report("memory-leak", l.declaration, {name, array ? "new[]" : "new"}); continue; }
            for (const auto& d : dels)
                if (const bool da = d.text().find('[') < d.text().find(name); da != array) r.report("delete-mismatch", d, {name, array ? "new[]" : "new", da ? "delete[]" : "delete"}, (array ? "delete[] " : "delete ") + name);
            r.report("raw-new", l.declaration, {name});
            continue;
        }
        Node call = v.is("cast_expression") ? v.field("value") : v;
        if (!call.is("call_expression")) continue;
        const auto fn = callee(call);
        if (fn == "malloc" || fn == "calloc") {
            r.report("malloc-in-cpp", l.declaration, {fn});
            const bool freed = std::any_of(us.begin(), us.end(), [](const Node& u) { const auto c = u.ancestor("call_expression"); return c && callee(c) == "free"; });
            if (!freed && !leaves) r.report("memory-leak", l.declaration, {name, fn});
        }
        for (const auto& [open, close] : resources) {
            if (fn != open) continue;
            bool closed = false, handedOver = false;
            for (const auto& u : us) {
                const auto c = u.ancestor("call_expression");
                if (c && callee(c) == close) closed = true;
                const auto p = u.parent();
                handedOver |= p.is("return_statement") || p.is("initializer_list") || (p.is("assignment_expression") && p.field("right") == u) || p.is("init_declarator") ||
                              (p.is("argument_list") && p.parent().is("call_expression") && callee(p.parent()).starts_with("unique_ptr"));
            }
            if (!closed && !handedOver) r.report("resource-leak", l.declaration, {name, std::string(open), std::string(close)});
        }
    }
    // Uso dopo delete: solo nello stesso blocco, dove l'ordine del testo è quello di esecuzione.
    for (const auto& d : f.body.all("delete_expression")) {
        if (d.named().empty() || !d.named().back().is("identifier")) continue;
        const auto name = d.named().back().text();
        const auto statement = d.parent();
        const auto block = statement.parent();
        if (!block.is("compound_statement")) continue;
        for (const auto& u : uses(block, name, statement.end())) {
            const auto p = u.parent();
            if (p.is("assignment_expression") && p.field("left") == u) break;  // riassegnato
            if (p.is("init_declarator") || p.is("pointer_declarator")) break;  // altra variabile con lo stesso nome
            if (isDereference(u) || p.is("delete_expression") || p.is("argument_list") || p.is("return_statement")) r.report("use-after-delete", p, {std::string(name)});
            break;
        }
    }
}
void misc(Reporter& r, const FunctionInfo& f) {
    static constexpr std::array<std::string_view, 3> conditional{"if_statement", "while_statement", "do_statement"};
    for (const auto type : conditional)
        for (const auto& n : f.body.all(type)) {
            auto c = n.field("condition");
            if (c.is("condition_clause")) c = c.field("value");
            else c = unparen(c);
            if (c.is("assignment_expression") && c.field("operator").text() == "=") {
                const auto text = std::string(c.text());
                r.report("assignment-in-condition", c, {text}, std::string(c.field("left").text()) + " == " + std::string(c.field("right").text()));
            }
        }
    std::set<std::string_view> own;
    const auto ls = locals(f.body);
    for (const auto& l : ls)
        if (!l.reference && !l.pointer && !l.array && l.declaration.text().find("static") == std::string_view::npos && !inLambda(l.name, f.body)) own.insert(l.name.text());
    const bool byRef = f.returnType.ends_with('&'), byPtr = f.returnType.ends_with('*');
    if (byRef || byPtr)
        for (const auto& ret : f.body.all("return_statement")) {
            if (ret.named().empty() || inLambda(ret, f.body)) continue;
            const auto v = unparen(ret.named().front());
            if (byRef && v.is("identifier") && own.contains(v.text())) r.report("return-local-address", ret, {std::string(v.text())});
            if (byPtr && v.is("pointer_expression") && v.text().starts_with("&") && own.contains(v.field("argument").text())) r.report("return-local-address", ret, {std::string(v.field("argument").text())});
        }
    for (const auto& l : ls) {
        if (!l.value || l.pointer || l.reference || l.array) continue;
        static constexpr std::array<std::string_view, 8> numeric{"int", "long", "short", "float", "double", "unsigned", "unsigned int", "long long"};
        const bool num = std::find(numeric.begin(), numeric.end(), l.type) != numeric.end();
        const auto v = unparen(l.value);
        const auto text = it(r) ? "una stringa" : "a string", number_ = it(r) ? "un numero" : "a number";
        if (num && (v.is("string_literal") || v.is("raw_string_literal") || v.is("concatenated_string"))) r.report("type-mismatch", l.declaration, {std::string(l.name.text()), l.type, text});
        if (l.type == "std::string" && v.is("number_literal") && l.declaration.text().find('=') != std::string_view::npos) r.report("type-mismatch", l.declaration, {std::string(l.name.text()), l.type, number_});
    }
    static constexpr std::array<std::pair<std::string_view, std::string_view>, 6> unsafe{{{"strcpy", "std::string"}, {"strcat", "std::string"}, {"sprintf", "snprintf / std::format"},
                                                                                         {"vsprintf", "vsnprintf"}, {"gets", "std::getline"}, {"lstrcpyA", "std::string"}}};
    for (const auto& c : f.body.all("call_expression")) {
        if (c.field("function").is("field_expression")) continue;
        const auto name = callee(c);
        for (const auto& [bad, good] : unsafe) if (name == bad) r.report("unsafe-c-function", c, {name, std::string(good)});
        if (name == "system" || name == "popen" || name == "_popen") {
            const auto args = c.field("arguments").named();
            if (!args.empty() && !args[0].is("string_literal")) r.report("command-execution", c, {name});
        }
    }
}
} // namespace

void immediateRules(Reporter& r) {
    guarded("syntax", [&] { syntax(r); });
    for (const auto& f : r.file.functions) {
        guarded("unused", [&] { unused(r, f); });
        guarded("pointers", [&] { pointers(r, f); });
        guarded("bounds", [&] { bounds(r, f); });
        guarded("ownership", [&] { ownership(r, f); });
        guarded("misc", [&] { misc(r, f); });
    }
}
} // namespace hc::analyzer::detail
