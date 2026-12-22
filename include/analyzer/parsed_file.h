#pragma once
/// @file parsed_file.h
/// Albero sintattico C++ (Tree-sitter) ed entità estratte da un file.
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include <tree_sitter/api.h>

#include "core/types.h"

namespace hc::analyzer {

/// Nodo dell'albero. Valido finché esiste il ParsedFile da cui proviene.
class Node {
public:
    Node() = default;
    Node(TSNode n, std::string_view source) : n_(n), src_(source) {}
    [[nodiscard]] bool valid() const { return !ts_node_is_null(n_); }
    explicit operator bool() const { return valid(); }
    [[nodiscard]] std::string_view type() const { return valid() ? ts_node_type(n_) : ""; }
    [[nodiscard]] bool is(std::string_view t) const { return type() == t; }
    [[nodiscard]] std::string_view text() const { return valid() ? src_.substr(begin(), end() - begin()) : std::string_view{}; }
    [[nodiscard]] std::size_t begin() const { return ts_node_start_byte(n_); }
    [[nodiscard]] std::size_t end() const { return ts_node_end_byte(n_); }
    [[nodiscard]] int line() const { return static_cast<int>(ts_node_start_point(n_).row) + 1; }
    [[nodiscard]] int endLine() const { return static_cast<int>(ts_node_end_point(n_).row) + 1; }
    [[nodiscard]] Node field(std::string_view name) const {
        return valid() ? Node(ts_node_child_by_field_name(n_, name.data(), static_cast<std::uint32_t>(name.size())), src_) : Node{};
    }
    [[nodiscard]] Node parent() const { return {ts_node_parent(n_), src_}; }
    [[nodiscard]] std::uint32_t count() const { return valid() ? ts_node_child_count(n_) : 0; }
    [[nodiscard]] Node child(std::uint32_t i) const { return {ts_node_child(n_, i), src_}; }
    [[nodiscard]] std::vector<Node> named() const;
    [[nodiscard]] Node firstChild(std::string_view type) const;
    [[nodiscard]] bool hasError() const { return ts_node_has_error(n_); }
    [[nodiscard]] bool isError() const { return ts_node_is_error(n_); }
    [[nodiscard]] bool isMissing() const { return ts_node_is_missing(n_); }
    [[nodiscard]] bool contains(const Node& o) const { return begin() <= o.begin() && o.end() <= end(); }
    bool operator==(const Node& o) const { return ts_node_eq(n_, o.n_); }
    /// Visita in profondità; la funzione restituisce false per non scendere nei figli.
    void walk(const std::function<bool(const Node&)>& visit) const;
    /// Tutti i discendenti di un tipo (nodo escluso).
    [[nodiscard]] std::vector<Node> all(std::string_view type) const;
    [[nodiscard]] Node ancestor(std::string_view type) const;
private:
    TSNode n_{};
    std::string_view src_;
};

struct Parameter { std::string type, name; Node node; };

struct FunctionInfo {
    std::string name;           ///< senza qualificazione
    std::string qualified;      ///< namespace e classe compresi
    std::string className;      ///< vuoto per le funzioni libere
    std::string returnType, signature;
    std::vector<Parameter> parameters;
    std::vector<std::string> calls;
    int line = 0, endLine = 0;
    int complexity = 1;         ///< complessità ciclomatica
    int nesting = 0;            ///< annidamento massimo dei blocchi di controllo
    int statements = 0;
    std::string bodyHash;       ///< hash del corpo senza spazi e commenti; vuoto se il corpo è breve
    Node node, body;
};
struct Field { std::string type, name; int line = 0; };
struct ClassInfo {
    std::string name, qualified, kind;  ///< kind: class o struct
    std::vector<std::string> bases;
    std::vector<Field> fields;
    int methods = 0, publicMethods = 0, virtualMethods = 0, pureVirtual = 0;
    bool hasDestructor = false, virtualDestructor = false, hasCopyControl = false, finalClass = false;
    int line = 0, endLine = 0;
    Node node, body;
};
struct Include { std::string target; bool system = false; int line = 0; };
struct SyntaxProblem { int line = 1, endLine = 1; std::string text, expected; };

/// Risultato immutabile dell'analisi sintattica.
class ParsedFile {
public:
    SnapshotPtr snapshot;
    std::vector<FunctionInfo> functions;
    std::vector<ClassInfo> classes;
    std::vector<std::string> namespaces;
    std::vector<Include> includes;
    std::vector<SyntaxProblem> syntaxProblems;

    [[nodiscard]] Node root() const { return {ts_tree_root_node(tree_.get()), snapshot->text}; }
    /// Funzione o classe più interna che contiene la riga; nullptr se nessuna.
    [[nodiscard]] const FunctionInfo* functionAt(int line) const;
    [[nodiscard]] const ClassInfo* classAt(int line) const;
private:
    friend class CppParser;
    struct Deleter { void operator()(TSTree* t) const { ts_tree_delete(t); } };
    std::unique_ptr<TSTree, Deleter> tree_;
};
using ParsedPtr = std::shared_ptr<const ParsedFile>;

/// Analizzatore sintattico. Un'istanza va usata da un solo thread per volta.
class CppParser {
public:
    CppParser();
    [[nodiscard]] ParsedPtr parse(SnapshotPtr snapshot) const;
private:
    struct Deleter { void operator()(TSParser* p) const { ts_parser_delete(p); } };
    std::unique_ptr<TSParser, Deleter> parser_;
};
} // namespace hc::analyzer
