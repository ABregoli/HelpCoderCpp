#include <algorithm>
#include <cmath>

#include <nlohmann/json.hpp>

#include "learning/learning.h"
#include "utils/file_util.h"
#include "utils/hash.h"
#include "utils/string_util.h"

namespace hc::learning {
using nlohmann::json;
namespace {
std::string promptFor(const Suggestion& s, const std::string& context) {
    return "Problema: " + s.title + "\n" + s.description + "\n\n" + (context.empty() ? "" : "Contesto:\n" + context + "\n\n") + "Codice da correggere:\n" + s.affectedCode;
}
std::string readable(const std::string& kind, const std::string& value) {
    static const std::map<std::string, std::string> names{{"naming.function", "nomi delle funzioni"}, {"naming.class", "nomi delle classi"}, {"naming.member", "nomi dei membri"}, {"naming.variable", "nomi delle variabili"},
                                                          {"indentation", "indentazione"}, {"braces", "graffe"}, {"ownership", "gestione della memoria"}, {"library", "librerie usate"}, {"pattern", "costrutti ricorrenti"}, {"architecture", "scelte architetturali"}};
    const auto it = names.find(kind);
    return (it == names.end() ? kind : it->second) + ": " + value;
}
} // namespace

void LearningStore::record(const Feedback& f) {
    db::Transaction t(c_);
    const auto& s = f.suggestion;
    auto st = c_.prepare("INSERT INTO feedback(project_id,suggestion_id,kind,rule_id,category,origin,file,function_name,original_code,proposed_code,final_code,context,created_at) "
                         "VALUES(NULLIF(?,0),(SELECT id FROM suggestions WHERE id=?),?,?,?,?,?,?,?,?,?,?,?)");
    st.bindAll(f.project, s.id, toString(f.kind), s.ruleId, hc::toString(s.category), hc::toString(s.origin), s.filePath, s.functionName, s.affectedCode, s.alternativeCode, f.finalCode, f.context, nowSeconds());
    st.run();
    const auto id = c_.lastInsertId();
    // Diventano esempi solo le scelte esplicite, mai i completamenti o le modifiche non collegate.
    std::string chosen, rejected;
    switch (f.kind) {
        case FeedbackKind::Applied:
        case FeedbackKind::Adopted: chosen = f.finalCode.empty() ? s.alternativeCode : f.finalCode; rejected = s.affectedCode; break;
        case FeedbackKind::Accepted: chosen = s.alternativeCode; rejected = s.affectedCode; break;
        case FeedbackKind::PatchEdited:
        case FeedbackKind::Corrected: chosen = f.finalCode; rejected = s.alternativeCode.empty() ? s.affectedCode : s.alternativeCode; break;
        case FeedbackKind::Rejected:
        case FeedbackKind::RolledBack: chosen = s.affectedCode; rejected = s.alternativeCode; break;
        case FeedbackKind::Intentional:
        case FeedbackKind::Completion: break;
    }
    if (!chosen.empty() && !rejected.empty() && chosen != rejected && !s.affectedCode.empty()) {
        auto tr = c_.prepare("INSERT INTO training_samples(feedback_id,prompt,chosen,rejected,created_at) VALUES(?,?,?,?,?)");
        tr.bindAll(id, promptFor(s, f.context), chosen, rejected, nowSeconds());
        tr.run();
    }
    t.commit();
}
PreferenceModel LearningStore::preferences() {
    PreferenceModel m;
    auto st = c_.prepare("SELECT rule_id,category,kind,created_at FROM feedback WHERE created_at>COALESCE((SELECT CAST(value AS INTEGER) FROM preferences WHERE scope='system' AND key='reset_at'),0)");
    const auto now = nowSeconds();
    while (st.step()) {
        const auto kind = st.text(2);
        double w = 0;
        for (int k = 0; k <= static_cast<int>(FeedbackKind::RolledBack); ++k) if (toString(static_cast<FeedbackKind>(k)) == kind) w = weightOf(static_cast<FeedbackKind>(k));
        if (w != 0) m.add(st.text(0), categoryFromString(st.text(1)).value_or(Category::Bug), w, static_cast<double>(now - st.integer(3)) / 86400.0);
    }
    return m;
}
void LearningStore::learnHabits(std::int64_t project) {
    db::Transaction t(c_);
    const auto scope = "habit:" + std::to_string(project);
    auto del = c_.prepare("DELETE FROM preferences WHERE scope=?");
    del.bind(1, scope);
    del.run();
    auto q = c_.prepare("SELECT kind,value,SUM(occurrences) n,SUM(SUM(occurrences)) OVER(PARTITION BY kind) total,ROW_NUMBER() OVER(PARTITION BY kind ORDER BY SUM(occurrences) DESC) r "
                        "FROM patterns WHERE project_id=? GROUP BY kind,value");
    q.bind(1, project);
    auto ins = c_.prepare("INSERT INTO preferences(scope,key,value,weight,updated_at) VALUES(?,?,?,?,?)");
    while (q.step()) {
        const auto kind = q.text(0);
        const double n = q.real(2), total = q.real(3);
        const auto rank = q.integer(4);
        const bool list = kind == "library" || kind == "pattern" || kind == "architecture";
        // Uno stile è un'abitudine quando prevale nettamente; per librerie e costrutti contano i più frequenti.
        if (list ? rank > 8 || n < 2 : rank > 1 || n < 8 || n < 0.7 * total) continue;
        ins.bindAll(scope, kind, q.text(1), n / total, nowSeconds());
        ins.run();
    }
    t.commit();
}
std::string LearningStore::promptSummary(std::int64_t project) {
    std::map<std::string, std::vector<std::string>> groups;
    const auto scope = "habit:" + std::to_string(project);
    auto q = c_.prepare("SELECT key,value FROM preferences WHERE scope=? ORDER BY key,weight DESC");
    q.bind(1, scope);
    while (q.step()) groups[q.text(0)].push_back(q.text(1));
    // Progetti precedenti: completano solo ciò che questo progetto non dice ancora.
    auto other = c_.prepare("SELECT key,value,COUNT(*) n FROM preferences WHERE scope LIKE 'habit:%' AND scope<>? GROUP BY key,value ORDER BY key,n DESC,SUM(weight) DESC");
    other.bind(1, scope);
    std::map<std::string, std::vector<std::string>> previous;
    while (other.step()) if (auto& v = previous[other.text(0)]; v.size() < 5) v.push_back(other.text(1));
    for (auto& [k, v] : previous) if (!groups.contains(k)) groups[k] = k.starts_with("naming") || k == "indentation" || k == "braces" ? std::vector<std::string>{v.front()} : v;
    std::string out;
    for (const auto& [k, v] : groups) out += "- " + readable(k, util::join(v, ", ")) + "\n";
    const auto model = preferences();
    std::vector<std::string> liked, disliked;
    for (const auto& [rule, t] : model.rules()) {
        if (t.positive >= 2 && t.positive > 2 * t.negative) liked.push_back(rule);
        if (t.negative >= 2 && t.negative > 2 * t.positive) disliked.push_back(rule);
    }
    if (!liked.empty()) out += "- suggerimenti di solito accettati: " + util::join(liked, ", ") + "\n";
    if (!disliked.empty()) out += "- suggerimenti di solito rifiutati: " + util::join(disliked, ", ") + "\n";
    // Correzioni recenti: esempi concreti di come l'utente preferisce scrivere.
    auto ex = c_.prepare("SELECT proposed_code,final_code FROM feedback WHERE kind='patch_edited' AND length(final_code) BETWEEN 1 AND 400 AND length(proposed_code) BETWEEN 1 AND 400 "
                         "AND created_at>COALESCE((SELECT CAST(value AS INTEGER) FROM preferences WHERE scope='system' AND key='reset_at'),0) ORDER BY id DESC LIMIT 2");
    while (ex.step()) out += "- a questa proposta:\n" + ex.text(0) + "  ha preferito:\n" + ex.text(1);
    return out;
}
LearningView LearningStore::view() {
    LearningView v;
    const auto count = [&](const char* sql) { auto s = c_.prepare(sql); return s.step() ? static_cast<int>(s.integer(0)) : 0; };
    v.feedback = count("SELECT COUNT(*) FROM feedback");
    v.samples = count("SELECT COUNT(*) FROM training_samples");
    const auto model = preferences();
    for (const auto& [rule, t] : model.rules()) {
        const double p = (t.positive + 1) / (t.positive + t.negative + 2);
        v.preferences.push_back({"Suggerimenti", rule, p >= 0.6 ? "graditi" : p <= 0.4 ? "sgraditi" : "neutri", p});
    }
    auto q = c_.prepare("SELECT COALESCE(p.name,'?'),r.key,r.value,r.weight FROM preferences r LEFT JOIN projects p ON r.scope='habit:'||p.id WHERE r.scope LIKE 'habit:%' ORDER BY p.name,r.key,r.weight DESC LIMIT 400");
    while (q.step()) {
        const auto label = readable(q.text(1), "");
        v.preferences.push_back({"Abitudini, " + q.text(0), label.substr(0, label.find(':')), q.text(2), q.real(3)});
    }
    auto f = c_.prepare("SELECT created_at,kind,rule_id,file,function_name FROM feedback ORDER BY id DESC LIMIT 200");
    while (f.step()) v.recent.push_back({f.integer(0), f.text(1), f.text(2), f.text(3), f.text(4)});
    return v;
}
void LearningStore::clear() {
    {
        db::Transaction t(c_);
        c_.exec("DELETE FROM training_samples; DELETE FROM feedback; DELETE FROM preferences;");
        t.commit();
    }
    // secure_delete azzera le pagine; il checkpoint le elimina anche dal file WAL.
    c_.exec("PRAGMA wal_checkpoint(TRUNCATE);");
}
void LearningStore::resetPreferences() {
    db::Transaction t(c_);
    c_.exec("DELETE FROM preferences;");
    auto s = c_.prepare("INSERT INTO preferences(scope,key,value,weight,updated_at) VALUES('system','reset_at',?,0,?)");
    s.bindAll(std::to_string(nowSeconds()), nowSeconds());
    s.run();
    t.commit();
}
ExportResult LearningStore::exportDataset(const std::filesystem::path& dir) {
    ExportResult r;
    std::string train, valid, pref;
    auto q = c_.prepare("SELECT t.prompt,t.chosen,t.rejected,f.kind,f.rule_id FROM training_samples t JOIN feedback f ON f.id=t.feedback_id ORDER BY t.id");
    const std::string system = "Sei un programmatore C++ esperto. Correggi il codice indicato rispettando lo stile dello sviluppatore. Rispondi solo con il codice.";
    const auto clean = [](const std::string& s) { return util::sanitizeUtf8(s); };
    while (q.step()) {
        const auto prompt = clean(q.text(0)), chosen = clean(q.text(1)), rejected = clean(q.text(2)), kind = q.text(3);
        pref += json{{"prompt", prompt}, {"chosen", chosen}, {"rejected", rejected}, {"metadata", {{"feedback", kind}, {"rule", q.text(4)}}}}.dump() + "\n";
        ++r.preference;
        // Un rifiuto insegna che cosa non proporre: serve solo per le preferenze, non come risposta da imitare.
        if (kind == "rejected" || kind == "rolled_back") continue;
        const auto line = json{{"messages", {{{"role", "system"}, {"content", system}}, {{"role", "user"}, {"content", prompt}}, {{"role", "assistant"}, {"content", chosen}}}}}.dump() + "\n";
        // Divisione stabile: lo stesso esempio finisce sempre nello stesso insieme.
        if (util::fnv1a(prompt) % 10 == 0) { valid += line; ++r.validation; } else { train += line; ++r.training; }
    }
    util::writeFileAtomic(dir / "train.jsonl", train);
    util::writeFileAtomic(dir / "valid.jsonl", valid);
    util::writeFileAtomic(dir / "preference.jsonl", pref);
    util::writeFileAtomic(dir / "manifest.json", json{{"format", "helpcoder-dataset-1"}, {"created_at", nowSeconds()}, {"train", r.training}, {"valid", r.validation}, {"preference", r.preference},
                                                      {"files", {{"train.jsonl", "conversazioni per SFT/LoRA"}, {"valid.jsonl", "convalida"}, {"preference.jsonl", "coppie chosen/rejected per DPO"}}}}.dump(2) + "\n");
    util::writeFileAtomic(dir / "LEGGIMI.md",
        "# Dataset di HelpCoderCpp\n\nContiene porzioni del tuo codice: trattalo come i sorgenti.\n\n"
        "- `train.jsonl` e `valid.jsonl`: conversazioni nel formato `messages`, per un addestramento LoRA supervisionato.\n"
        "- `preference.jsonl`: coppie `prompt` / `chosen` / `rejected`, per DPO.\n\n"
        "## Fine-tuning LoRA\n\nHelpCoderCpp prepara i dati ma non esegue l'addestramento, che richiede in genere una GPU:\n\n"
        "1. Scegli lo stesso modello base che usi in Ollama o llama.cpp, nella versione non quantizzata.\n"
        "2. Addestra un adattatore LoRA con uno strumento che accetti il formato `messages`. Sotto qualche centinaio di esempi il risultato è poco affidabile: controlla l'errore su `valid.jsonl`.\n"
        "3. Converti l'adattatore in GGUF con `convert_lora_to_gguf.py` di llama.cpp.\n"
        "4. Per llama.cpp avvia `llama-server -m modello.gguf --lora adattatore.gguf`. Per Ollama crea un Modelfile con `FROM` (modello base) e `ADAPTER ./adattatore.gguf`, poi `ollama create nome -f Modelfile`.\n"
        "5. Indica il nuovo modello nelle impostazioni di HelpCoderCpp.\n");
    return r;
}
} // namespace hc::learning
