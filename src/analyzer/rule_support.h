#pragma once
// Strumenti interni condivisi dai gruppi di regole.
#include <initializer_list>
#include <set>

#include "analyzer/rules.h"

namespace hc::analyzer::detail {

class Reporter {
public:
    Reporter(const ParsedFile& f, const RuleOptions& o) : file(f), options(o) {}
    const ParsedFile& file;
    const RuleOptions& options;
    std::vector<Suggestion> found;
    /// Segnala la regola sulle righe del nodo. args sostituisce {0}, {1}… nei testi.
    /// Con replacement non vuoto il suggerimento contiene una patch per il nodo.
    void report(std::string_view id, const Node& where, std::initializer_list<std::string> args, const std::string& replacement = {});
    void reportLines(std::string_view id, int first, int last, std::initializer_list<std::string> args);
private:
    void fill(Suggestion& s, std::string_view id, std::initializer_list<std::string> args) const;
};

/// Dichiarazione locale con nome e valore iniziale.
struct Local { Node declaration, declarator, name, value; std::string type; bool pointer = false, reference = false, array = false;
               bool ambiguous = false; };  ///< ambiguous: "T x(y);" per la grammatica può essere anche una funzione
std::vector<Local> locals(const Node& body);
/// Usi dell'identificatore dentro scope, dopo il byte indicato, in ordine.
std::vector<Node> uses(const Node& scope, std::string_view name, std::size_t after = 0);
/// Nome chiamato, senza oggetto né argomenti di template; con qualified conserva "std::".
std::string callee(const Node& call, bool qualified = false);
bool insideLoop(const Node& n, const Node& limit);
/// true se n dereferenzia direttamente l'identificatore (*p, p->x, p[i]).
bool isDereference(const Node& identifier);
bool heavyType(std::string_view type);

void immediateRules(Reporter& r);
void deepRules(Reporter& r);
void predictiveRules(Reporter& r);
void guarded(const char* name, const std::function<void()>& f);
} // namespace hc::analyzer::detail
