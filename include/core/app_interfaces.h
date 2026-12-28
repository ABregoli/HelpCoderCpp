#pragma once
/// @file app_interfaces.h
/// Contratto fra logica applicativa e interfaccia grafica: la UI conosce solo questi tipi.
#include <cstdint>
#include <string>
#include <vector>

#include "core/settings.h"
#include "core/types.h"

namespace hc {

enum class EngineState { Disabled, Offline, Loading, Ready, Busy };

struct AppStatus {
    std::string projectName, projectRoot;
    std::string currentFile, currentFunction;
    std::string backend, model;
    EngineState engine = EngineState::Disabled;
    std::string engineDetail;   ///< spiegazione leggibile dello stato
    std::string engineDevice;   ///< GPU, CPU, GPU+CPU; vuoto se non si sa
    std::string analysis;       ///< es. "Analisi AI di main.cpp"
    bool analyzing = false;
    double averageAiMs = 0;
    int editors = 0;            ///< editor collegati
};

struct HistoryRow {
    std::int64_t when = 0;
    std::string file, kind, trigger, model, outcome;
    std::int64_t durationMs = 0;
    int findings = 0;
};
struct AppliedRow {
    std::int64_t id = 0, when = 0;
    std::string file, target;
    bool rolledBack = false, canRollback = false;
};
struct ProjectOverview {
    int files = 0, symbols = 0, analyses = 0, open = 0, accepted = 0, rejected = 0, applied = 0;
    double averageAiMs = 0;
    std::vector<HistoryRow> history;
    std::vector<AppliedRow> changes;
};

/// Anteprima di una patch: la UI calcola e mostra le differenze.
struct PatchPreview {
    std::int64_t suggestionId = 0;
    std::string title, path, sideEffects;
    std::string originalText, proposedText;  ///< contenuto completo del file prima e dopo
    int approvedCount = 0;                   ///< patch approvate in attesa di essere applicate
};
struct PatchOutcome {
    bool ok = false;
    std::string message;
    int approvedCount = 0;
};

/// Domanda libera sul codice con la risposta ricevuta.
struct ChatTurn { std::string question, answer; };

struct LearningRow { std::string group, name, value; double weight = 0; };
struct FeedbackRow { std::int64_t when = 0; std::string kind, rule, file, function; };
struct LearningView {
    bool enabled = false, projectExcluded = false;
    int feedback = 0, samples = 0;
    std::vector<LearningRow> preferences;
    std::vector<FeedbackRow> recent;
};

/// Modello che l'utente può scaricare con un comando esplicito.
struct ModelOffer {
    std::string id, label, note;
    std::string source;             ///< pagina di provenienza
    std::string folder;             ///< cartella di destinazione su questo computer
    std::uintmax_t bytes = 0;
};
struct DownloadStatus {
    std::string label, message;     ///< message: testo per l'utente
    std::string path;               ///< file pronto all'uso; vuoto finché non è completo e verificato
    std::uintmax_t done = 0, total = 0;
    bool active = false;
};

/// Che cosa comporta usare un'API esterna.
struct ExternalApiInfo {
    std::string error;              ///< perché l'indirizzo non è ammesso; vuoto se va bene
    std::string host;
    bool local = false;             ///< server su questo computer: il codice non esce
    bool lan = false;               ///< altro computer della rete locale
    bool hasKey = false;            ///< c'è una chiave salvata per questo server
};

/// Notifiche verso la UI. Arrivano da thread di lavoro: l'implementazione le porta sul Main Thread.
class IAppEvents {
public:
    virtual ~IAppEvents() = default;
    virtual void onStatus(const AppStatus&) = 0;
    /// Sostituisce tutti i suggerimenti visibili del file.
    virtual void onSuggestions(const std::string& file, const std::vector<Suggestion>&) = 0;
    virtual void onOverview(const ProjectOverview&) = 0;
    virtual void onPatchReady(const PatchPreview&) = 0;
    virtual void onPatchOutcome(const PatchOutcome&) = 0;
    /// Testo di approfondimento in arrivo a blocchi; done indica la fine.
    virtual void onExplanation(std::int64_t suggestionId, const std::string& chunk, bool done) = 0;
    /// Risposta a IAppActions::ask, a blocchi. Con failed il blocco spiega perché non è arrivata.
    virtual void onAnswer(std::int64_t request, const std::string& chunk, bool done, bool failed) = 0;
    virtual void onLearning(const LearningView&) = 0;
    virtual void onModels(const std::vector<std::string>& models, const std::string& error) = 0;
    /// Schede grafiche che il modello integrato può usare.
    virtual void onGpus(const std::vector<std::string>& names) = 0;
    virtual void onDownload(const DownloadStatus&) = 0;
    virtual void onNotice(Severity, const std::string& text) = 0;
    /// Il progetto è cambiato: la UI elimina i dati di quello precedente.
    virtual void onProjectOpened(const std::string& root) = 0;
};

/// Azioni richieste dalla UI. Nessuna blocca: i risultati arrivano tramite IAppEvents.
class IAppActions {
public:
    virtual ~IAppActions() = default;
    virtual void openProject(const std::string& root) = 0;
    /// Analisi su richiesta del file corrente, o di quello indicato.
    virtual void analyzeNow(const std::string& file = {}) = 0;
    virtual void accept(std::int64_t suggestion) = 0;
    virtual void reject(std::int64_t suggestion) = 0;
    virtual void snooze(std::int64_t suggestion) = 0;
    virtual void explain(std::int64_t suggestion, const std::string& question) = 0;
    /// Domanda libera sul file corrente e sul progetto. request distingue le risposte, history è la conversazione precedente.
    virtual void ask(std::int64_t request, const std::string& question, const std::vector<ChatTurn>& history) = 0;
    virtual void stopAnswer() = 0;
    virtual void requestPatch(std::int64_t suggestion) = 0;
    /// Approva i blocchi indicati (indici della diff mostrata). Non scrive nulla.
    virtual void approvePatch(std::int64_t suggestion, const std::vector<std::size_t>& hunks) = 0;
    /// Applica tutte le patch approvate, con verifica e copia di sicurezza.
    virtual void applyApproved() = 0;
    virtual void rollback(std::int64_t change) = 0;
    [[nodiscard]] virtual Settings settings() const = 0;
    virtual void updateSettings(const Settings&) = 0;
    /// Interroga il server indicato senza salvare nulla. apiKey, se presente, vale al posto di quella salvata.
    virtual void queryModels(const ModelSettings&, const std::string& apiKey) = 0;
    [[nodiscard]] virtual ExternalApiInfo externalApi(const std::string& url) const = 0;
    /// Conserva cifrata la chiave per quel server; vuota la elimina. Restituisce il motivo se non riesce.
    virtual std::string saveApiKey(const std::string& url, const std::string& key) = 0;
    /// Avvia il motore AI, o riprova dopo un errore, con le impostazioni salvate.
    virtual void startEngine() = 0;
    /// Cerca le schede grafiche: la risposta arriva con onGpus.
    virtual void queryGpus() = 0;
    /// Riprova la scheda grafica anche se l'ultima volta ha chiuso il programma. Va seguita da startEngine() o updateSettings().
    virtual void allowGpu() = 0;
    [[nodiscard]] virtual std::vector<ModelOffer> modelOffers() const = 0;
    /// Scarica un modello da Internet. Da chiamare solo dopo la conferma dell'utente.
    virtual void downloadModel(const std::string& id) = 0;
    virtual void cancelDownload() = 0;
    virtual void refreshLearning() = 0;
    virtual void clearLearning() = 0;
    virtual void resetPreferences() = 0;
    virtual void setProjectLearningExcluded(bool) = 0;
    virtual void exportDataset(const std::string& directory) = 0;
};

} // namespace hc
