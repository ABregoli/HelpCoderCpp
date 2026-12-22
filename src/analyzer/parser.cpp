#include <algorithm>
#include <set>
#include <stdexcept>

#include "analyzer/parsed_file.h"
#include "utils/hash.h"
#include "utils/string_util.h"

extern "C" const TSLanguage* tree_sitter_cpp(void);

namespace hc::analyzer {
namespace {
constexpr int kMaxDepth = 900;  // protegge lo stack da sorgenti patologici

void walkNode(const Node& n, const std::function<bool(const Node&)>& f, int depth) {
    if (!f(n) || depth > kMaxDepth) return;
    for (std::uint32_t i = 0; i < n.count(); ++i) walkNode(n.child(i), f, depth + 1);
}
/// Scende nei dichiaratori annidati (puntatori, riferimenti, funzioni) fino al nome.
Node declaratorName(Node d) {
    while (d) {
        const auto t = d.type();
        if (t == "identifier" || t == "field_identifier" || t == "qualified_identifier" || t == "destructor_name" || t == "operator_name" ||
            t == "operator_cast" || t == "template_function" || t == "type_identifier") return d;
        auto next = d.field("declarator");
        if (!next) for (const auto& c : d.named()) if (c.type().ends_with("declarator") || c.is("identifier") || c.is("field_identifier")) { next = c; break; }
        d = next;
    }
    return {};
}
Node functionDeclarator(Node d) {
    while (d && !d.is("function_declarator")) {
        auto next = d.field("declarator");
        if (!next) for (const auto& c : d.named()) if (c.type().ends_with("declarator")) { next = c; break; }
        d = next;
    }
    return d;
}
std::string declaredType(const Node& decl) {
    std::string t = util::collapseWhitespace(decl.field("type").text());
    for (const auto& c : decl.named()) if (c.is("type_qualifier") && c.text() == "const") { t = "const " + t; break; }
    for (auto d = decl.field("declarator"); d; d = d.field("declarator")) {
        if (d.is("pointer_declarator") || d.is("abstract_pointer_declarator")) t += "*";
        else if (d.is("reference_declarator") || d.is("abstract_reference_declarator")) { t += d.text().starts_with("&&") ? "&&" : "&"; break; }
        else if (d.is("array_declarator")) t += "[]";
    }
    return t;
}
bool isControl(std::string_view t) {
    return t == "if_statement" || t == "for_statement" || t == "for_range_loop" || t == "while_statement" || t == "do_statement" || t == "switch_statement" || t == "try_statement";
}
void measure(const Node& n, FunctionInfo& f, int nesting, int depth) {
    if (depth > kMaxDepth) return;
    const auto t = n.type();
    if (t == "lambda_expression" && depth > 0) nesting = 0;
    if (t == "if_statement" || t == "for_statement" || t == "for_range_loop" || t == "while_statement" || t == "do_statement" || t == "catch_clause" || t == "conditional_expression") ++f.complexity;
    else if (t == "case_statement" && n.field("value")) ++f.complexity;
    else if (t == "binary_expression") { const auto op = n.field("operator").text(); if (op == "&&" || op == "||" || op == "and" || op == "or") ++f.complexity; }
    if (t.ends_with("_statement") || t == "declaration" || t == "for_range_loop") ++f.statements;
    if (isControl(t)) {
        const bool elseIf = t == "if_statement" && n.parent().is("else_clause");
        if (!elseIf) f.nesting = std::max(f.nesting, ++nesting);
    }
    if (t == "call_expression") {
        const auto callee = n.field("function");
        auto name = callee.is("field_expression") ? callee.field("field").text() : callee.text();
        name = name.substr(0, name.find('<'));
        if (const auto p = name.rfind("::"); p != std::string_view::npos) name.remove_prefix(p + 2);
        if (!name.empty() && name.size() < 100) f.calls.emplace_back(name);
    }
    for (std::uint32_t i = 0; i < n.count(); ++i) measure(n.child(i), f, nesting, depth + 1);
}
std::string normalizedHash(const Node& body) {
    std::string s;
    int tokens = 0;
    body.walk([&](const Node& n) {
        if (n.is("comment")) return false;
        if (n.count() == 0) { s += n.text(); s += ' '; ++tokens; }
        return true;
    });
    return tokens >= 40 ? util::sha256(s) : std::string{};
}

class Extractor {
public:
    explicit Extractor(ParsedFile& out) : out_(out) {}
    void visit(const Node& n, int depth) {
        if (depth > kMaxDepth) return;
        const auto t = n.type();
        if (n.isMissing() || n.isError()) problem(n);
        if (t == "namespace_definition") {
            const auto name = std::string(n.field("name").text());
            if (!name.empty()) { scope_.push_back(name); out_.namespaces.push_back(util::join(scope_, "::")); }
            children(n, depth);
            if (!name.empty()) scope_.pop_back();
            return;
        }
        if ((t == "class_specifier" || t == "struct_specifier") && n.field("body")) { classDef(n, depth); return; }
        if (t == "function_definition") function(n);
        if (t == "preproc_include") {
            const auto p = n.field("path");
            auto s = p.text();
            if (s.size() > 2) out_.includes.push_back({std::string(s.substr(1, s.size() - 2)), p.is("system_lib_string"), n.line()});
        }
        children(n, depth);
    }
private:
    void children(const Node& n, int depth) { for (std::uint32_t i = 0; i < n.count(); ++i) visit(n.child(i), depth + 1); }
    void problem(const Node& n) {
        if (out_.syntaxProblems.size() >= 20) return;
        SyntaxProblem p{n.line(), n.endLine(), std::string(n.text().substr(0, 200)), n.isMissing() ? std::string(n.type()) : ""};
        // Un errore grande contiene spesso errori più precisi: si riduce alla prima riga.
        if (p.endLine - p.line > 3) p.endLine = p.line;
        if (!out_.syntaxProblems.empty() && out_.syntaxProblems.back().line == p.line) return;
        out_.syntaxProblems.push_back(std::move(p));
    }
    void function(const Node& n) {
        const auto fd = functionDeclarator(n.field("declarator"));
        const auto body = n.field("body");
        if (!fd || !body) return;
        const auto name = declaratorName(fd.field("declarator"));
        FunctionInfo f;
        const auto full = util::collapseWhitespace(name.text());
        const auto sep = full.rfind("::");
        f.name = sep == std::string::npos ? full : full.substr(sep + 2);
        std::string prefix = util::join(scope_, "::");
        f.className = classes_.empty() ? "" : classes_.back();
        if (sep != std::string::npos) { const auto owner = full.substr(0, sep); f.className = owner.substr(owner.rfind("::") == std::string::npos ? 0 : owner.rfind("::") + 2); }
        f.qualified = prefix.empty() ? full : prefix + "::" + full;
        f.returnType = declaredType(n);
        const auto until = body.begin() - n.begin();
        f.signature = util::collapseWhitespace(n.text().substr(0, until));
        if (const auto ps = fd.field("parameters"))
            for (const auto& p : ps.named())
                if (p.is("parameter_declaration") || p.is("optional_parameter_declaration"))
                    f.parameters.push_back({declaredType(p), std::string(declaratorName(p.field("declarator")).text()), p});
        f.line = n.line();
        f.endLine = n.endLine();
        f.node = n;
        f.body = body;
        measure(body, f, 0, 0);
        std::sort(f.calls.begin(), f.calls.end());
        f.calls.erase(std::unique(f.calls.begin(), f.calls.end()), f.calls.end());
        f.bodyHash = normalizedHash(body);
        out_.functions.push_back(std::move(f));
    }
    void classDef(const Node& n, int depth) {
        ClassInfo c;
        c.name = std::string(n.field("name").text());
        c.kind = n.is("class_specifier") ? "class" : "struct";
        c.node = n;
        c.body = n.field("body");
        c.line = n.line();
        c.endLine = n.endLine();
        for (const auto& k : n.named()) {
            if (k.is("base_class_clause")) for (const auto& b : k.named()) if (b.is("type_identifier") || b.is("qualified_identifier") || b.is("template_type")) c.bases.emplace_back(b.text());
            if (k.is("virtual_specifier") && k.text() == "final") c.finalClass = true;
        }
        bool isPublic = c.kind == "struct";
        for (std::uint32_t i = 0; i < c.body.count(); ++i) {
            auto m = c.body.child(i);
            if (m.is("access_specifier")) { isPublic = m.text().starts_with("public"); continue; }
            if (m.is("template_declaration")) for (const auto& k : m.named()) if (k.is("function_definition") || k.is("declaration")) m = k;
            if (!(m.is("function_definition") || m.is("field_declaration") || m.is("declaration"))) continue;
            const auto fd = functionDeclarator(m.field("declarator"));
            const auto inner = fd ? fd.field("declarator") : Node{};
            if (fd && !inner.is("parenthesized_declarator")) {  // (*f)(...) è un puntatore a funzione, cioè un dato
                method(m, fd, c, isPublic);
            } else if (m.is("field_declaration")) {
                for (std::uint32_t k = 0; k < m.count(); ++k)
                    if (const auto d = declaratorName(m.child(k)); d && (d.is("field_identifier")) && !(m.child(k) == m.field("type")))
                        c.fields.push_back({declaredType(m), std::string(d.text()), m.line()});
            }
        }
        std::string prefix = util::join(scope_, "::");
        c.qualified = prefix.empty() ? c.name : prefix + "::" + c.name;
        if (!c.name.empty()) { scope_.push_back(c.name); classes_.push_back(c.name); }
        const auto named = !c.name.empty();
        const auto body = c.body;
        if (named) out_.classes.push_back(std::move(c));
        children(body, depth + 1);
        if (named) { scope_.pop_back(); classes_.pop_back(); }
    }
    static void method(const Node& m, const Node& fd, ClassInfo& c, bool isPublic) {
        const auto name = declaratorName(fd.field("declarator"));
        const auto text = m.text();
        const auto head = m.field("body") ? text.substr(0, m.field("body").begin() - m.begin()) : text;
        const auto ids = util::identifiers(head);
        const bool isVirtual = std::find(ids.begin(), ids.end(), "virtual") != ids.end() || std::find(ids.begin(), ids.end(), "override") != ids.end();
        const auto params = fd.field("parameters").text();
        if (name.is("destructor_name") || name.text().starts_with("~")) {
            c.hasDestructor = true;
            // "= default" non gestisce risorse.
            if (text.find("default") != std::string_view::npos) c.hasDestructor = isVirtual;
            c.virtualDestructor = isVirtual;
            return;
        }
        const bool self = util::identifiers(params).size() > 0 && params.find(c.name) != std::string_view::npos && params.find('&') != std::string_view::npos;
        if (self && (name.text() == c.name || name.text() == "operator=" || name.text() == "operator =")) { c.hasCopyControl = true; return; }
        if (name.text() == c.name) return;
        ++c.methods;
        c.publicMethods += isPublic;
        c.virtualMethods += isVirtual;
        const auto compact = util::replaceAll(std::string(text), " ", "");
        c.pureVirtual += isVirtual && compact.ends_with("=0;");
    }
    ParsedFile& out_;
    std::vector<std::string> scope_, classes_;
};
} // namespace

std::vector<Node> Node::named() const {
    std::vector<Node> out;
    if (!valid()) return out;
    const auto n = ts_node_named_child_count(n_);
    out.reserve(n);
    for (std::uint32_t i = 0; i < n; ++i) out.emplace_back(ts_node_named_child(n_, i), src_);
    return out;
}
Node Node::firstChild(std::string_view t) const {
    for (std::uint32_t i = 0; i < count(); ++i) if (child(i).is(t)) return child(i);
    return {};
}
void Node::walk(const std::function<bool(const Node&)>& f) const { if (valid()) walkNode(*this, f, 0); }
std::vector<Node> Node::all(std::string_view t) const {
    std::vector<Node> out;
    walk([&](const Node& n) { if (n.is(t) && !(n == *this)) out.push_back(n); return true; });
    return out;
}
Node Node::ancestor(std::string_view t) const {
    if (!valid()) return {};
    for (auto p = parent(); p; p = p.parent()) if (p.is(t)) return p;
    return {};
}

const FunctionInfo* ParsedFile::functionAt(int line) const {
    const FunctionInfo* best = nullptr;
    for (const auto& f : functions) if (f.line <= line && line <= f.endLine && (!best || f.line >= best->line)) best = &f;
    return best;
}
const ClassInfo* ParsedFile::classAt(int line) const {
    const ClassInfo* best = nullptr;
    for (const auto& c : classes) if (c.line <= line && line <= c.endLine && (!best || c.line >= best->line)) best = &c;
    if (best) return best;
    if (const auto* f = functionAt(line); f && !f->className.empty())
        for (const auto& c : classes) if (c.name == f->className) return &c;
    return nullptr;
}

CppParser::CppParser() : parser_(ts_parser_new()) {
    if (!ts_parser_set_language(parser_.get(), tree_sitter_cpp())) throw std::runtime_error("grammatica C++ non compatibile con Tree-sitter");
}
ParsedPtr CppParser::parse(SnapshotPtr snapshot) const {
    auto out = std::make_shared<ParsedFile>();
    out->snapshot = std::move(snapshot);
    const auto& text = out->snapshot->text;
    out->tree_.reset(ts_parser_parse_string(parser_.get(), nullptr, text.data(), static_cast<std::uint32_t>(text.size())));
    if (!out->tree_) throw std::runtime_error("analisi sintattica non riuscita");
    Extractor(*out).visit(out->root(), 0);
    return out;
}
} // namespace hc::analyzer
