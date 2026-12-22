#pragma once
/// @file context_manager.h
/// Indice locale del progetto e recupero del contesto pertinente (RAG).
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <stop_token>
#include <string>
#include <vector>

#include "analyzer/parsed_file.h"
#include "analyzer/rules.h"
#include "core/worker_queue.h"
#include "database/sqlite.h"
#include "monitoring/project_filter.h"

namespace hc::context {

/// Trasforma testi in vettori normalizzati. id distingue vettori non confrontabili fra loro.
class IEmbedder {
public:
    virtual ~IEmbedder() = default;
    [[nodiscard]] virtual std::string id() const = 0;
    virtual std::vector<std::vector<float>> embed(const std::vector<std::string>& texts, std::stop_token st) = 0;
};
/// Vettori lessicali: parole degli identificatori proiettate con hashing. Nessun modello richiesto.
class LexicalEmbedder final : public IEmbedder {
public:
    static constexpr std::size_t kDimensions = 384;
    [[nodiscard]] std::string id() const override { return "lexical-1"; }
    std::vector<std::vector<float>> embed(const std::vector<std::string>& texts, std::stop_token st) override;
};
/// Vettori prodotti da un modello locale. Se il modello non risponde l'errore passa al chiamante.
class ModelEmbedder final : public IEmbedder {
public:
    using Function = std::function<std::vector<std::vector<float>>(const std::vector<std::string>&, std::stop_token)>;
    ModelEmbedder(std::string model, Function f) : model_(std::move(model)), f_(std::move(f)) {}
    [[nodiscard]] std::string id() const override { return "model:" + model_; }
    std::vector<std::vector<float>> embed(const std::vector<std::string>& texts, std::stop_token st) override;
private:
    std::string model_;
    Function f_;
};

struct ContextQuery {
    analyzer::ParsedPtr file;
    int firstLine = 1, lastLine = 1;     ///< parte già mostrata al modello
    std::size_t maxTokens = 2000;
};
struct SearchHit { std::string file, title, text; int firstLine = 0, lastLine = 0; double score = 0; };
struct Twin { std::string qualified, file; int line = 0; };

/// I metodi vanno chiamati dal Context Thread; l'accesso a SQLite passa dal Database Worker.
class ContextManager {
public:
    ContextManager(WorkerQueue& database, db::Connection& connection);

    void open(std::int64_t project, ProjectFilter filter);
    /// Cambia il tipo di vettori: i file verranno indicizzati di nuovo alla prossima scansione.
    void setEmbedder(std::shared_ptr<IEmbedder> e);
    /// Aggiorna i file cambiati ed elimina quelli scomparsi. Restituisce i file indicizzati.
    int indexProject(std::stop_token st, const std::function<void(int done)>& progress = {});
    /// Indicizza un file se il contenuto è diverso da quello già presente. true se aggiornato.
    bool indexFile(const SnapshotPtr& s, std::stop_token st = {});
    void removeFile(const std::string& path);

    /// Testo con le parti del progetto utili a capire il codice, entro il limite di token.
    std::string build(const ContextQuery& q, std::stop_token st);
    std::vector<SearchHit> search(const std::string& text, std::size_t limit, const std::string& excludeFile, std::stop_token st);
    /// Funzioni con lo stesso corpo in altri file, per ciascuna funzione del file.
    std::map<std::string, Twin> duplicates(const analyzer::ParsedFile& f);
    /// Convenzioni di tutto il progetto.
    analyzer::ConventionProfile conventions();
private:
    [[nodiscard]] std::string relative(const std::string& path) const;
    WorkerQueue& db_;
    db::Connection& c_;
    analyzer::CppParser parser_;
    std::shared_ptr<IEmbedder> embedder_;
    std::int64_t project_ = 0;
    ProjectFilter filter_;
};
} // namespace hc::context
