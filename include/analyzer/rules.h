#pragma once
/// @file rules.h
/// Regole di analisi statica basate sull'albero sintattico.
#include <functional>
#include <map>
#include <string>
#include <string_view>
#include <vector>

#include "analyzer/parsed_file.h"
#include "core/types.h"

namespace hc::analyzer {

enum class RuleLevel { Immediate, Deep, Predictive };

/// Abitudini del progetto ricavate dal codice già scritto; le conta il Context Manager.
struct ConventionProfile {
    /// Per ogni tipo di nome (function, class, variable, member) quante volte compare ciascuno stile.
    std::map<std::string, std::map<std::string, int>> naming;
    int smartPointers = 0, rawNew = 0;
    /// Stile usato in almeno l'80% dei casi su almeno 12 esempi; vuoto se non c'è una convenzione chiara.
    [[nodiscard]] std::string dominant(const std::string& kind) const;
    void add(const ConventionProfile& o);
};
/// Stile di un identificatore: camelCase, PascalCase, snake_case, UPPER_CASE; vuoto se ambiguo (una sola parola minuscola).
std::string namingStyle(std::string_view id);
ConventionProfile measureConventions(const ParsedFile& f);

struct RuleOptions {
    AnalysisDepth depth = AnalysisDepth::Standard;
    bool predictive = true;
    std::string language = "it";
    const ConventionProfile* conventions = nullptr;
    /// Valori precedenti di una metrica (complexity, lines, methods) di una funzione o classe, dal più vecchio.
    std::function<std::vector<int>(const std::string& entity, const std::string& metric)> history;
};

/// Esegue le regole previste dalla profondità richiesta. Una regola che fallisce non blocca le altre.
std::vector<Suggestion> runRules(const ParsedFile& f, const RuleOptions& o);

/// Descrizione di una regola, per la documentazione e l'interfaccia.
struct RuleInfo { std::string id, title; Category category; Severity severity; RuleLevel level; };
std::vector<RuleInfo> ruleCatalog(const std::string& language);
} // namespace hc::analyzer
