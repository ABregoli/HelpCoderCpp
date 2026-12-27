#pragma once
/// @file backend.h
/// Interfaccia astratta dei motori AI e registro delle implementazioni.
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <stdexcept>
#include <stop_token>
#include <string>
#include <string_view>
#include <vector>

#include "core/settings.h"

namespace hc::ai {

/// Errore di comunicazione con il modello, già formulato per l'utente.
class AiError : public std::runtime_error {
public:
    enum class Kind { Blocked, NotStarted, Unreachable, ModelMissing, BadResponse, Timeout, Cancelled };
    AiError(Kind k, const std::string& what) : std::runtime_error(what), kind(k) {}
    Kind kind;
};

struct Message { std::string role, content; };  ///< role: system, user, assistant
struct ChatRequest {
    std::string model;
    std::vector<Message> messages;
    double temperature = 0.2;
    int contextSize = 8192;
    int maxTokens = 2048;
    std::string jsonSchema;  ///< se presente, la risposta deve rispettarlo
};
/// Completamento del codice fra before e after.
struct CompletionRequest {
    std::string model;
    std::string before, after;
    std::string file;      ///< nome da mostrare al modello
    std::string context;   ///< altre parti utili del progetto; un backend può ignorarle
    int maxTokens = 128;
    /// Riceve il testo prodotto finora; true ferma il modello. Ollama e llama-server si fermano solo a maxTokens.
    std::function<bool(std::string_view)> enough;
    int contextSize = 8192;  ///< lo riempie AiEngine
};
/// Dove gira il modello caricato.
struct DeviceInfo {
    std::string text;   ///< frase per l'utente; vuota se il backend non lo sa
    std::string label;  ///< GPU, CPU oppure GPU+CPU
    bool failed = false;  ///< la scheda grafica era prevista ma non ha funzionato
};
struct ChatResult { std::string text; int promptTokens = 0, outputTokens = 0; bool truncated = false; };

/// Backend AI. Le chiamate sono bloccanti e vanno eseguite sull'AI Worker (o sul Context Thread per embed).
/// La richiesta di stop chiude il collegamento e produce AiError::Cancelled.
class IAiBackend {
public:
    virtual ~IAiBackend() = default;
    [[nodiscard]] virtual std::string name() const = 0;
    [[nodiscard]] virtual std::vector<std::string> listModels(std::stop_token st) = 0;
    /// true se la prossima richiesta deve prima caricare il modello, operazione che può durare minuti.
    [[nodiscard]] virtual bool needsLoading() const { return false; }
    [[nodiscard]] virtual DeviceInfo device() const { return {}; }
    /// onChunk riceve il testo man mano che arriva; può essere vuota.
    virtual ChatResult chat(const ChatRequest& r, const std::function<void(const std::string&)>& onChunk, std::stop_token st) = 0;
    /// Completa il codice. Passa davanti a chat() se il backend lo permette. Lancia AiError se il modello non ne è capace.
    virtual std::string complete(const CompletionRequest&, std::stop_token) { throw AiError(AiError::Kind::BadResponse, "Questo motore AI non completa il codice"); }
    /// Un vettore per ogni testo.
    virtual std::vector<std::vector<float>> embed(const std::string& model, const std::vector<std::string>& texts, std::stop_token st) = 0;
};

/// Crea i backend per nome. Per aggiungerne uno basta registrarne la funzione di creazione.
class BackendFactory {
public:
    struct Endpoint {
        std::string url;
        int timeoutSeconds = 180;
        std::string model{};         ///< file GGUF, solo per kLocalLlama
        int contextSize = 8192;      ///< idem: si decide al caricamento
        std::string device{kGpuAuto};  ///< idem: kGpuAuto, kGpuNone o il nome di una scheda grafica
        std::filesystem::path gpuMarker{};  ///< idem: vedi GpuTrial; lo riempie create()
        std::filesystem::path keys{};       ///< file delle chiavi, solo per kExternalApi; lo riempie create()
        std::string apiKey{};               ///< idem: chiave da provare al posto di quella salvata
        bool operator==(const Endpoint&) const = default;
    };
    using Creator = std::function<std::unique_ptr<IAiBackend>(const Endpoint&)>;
    /// Contiene già "ollama", "llamacpp", kLocalLlama e kExternalApi.
    BackendFactory();
    void add(const std::string& name, Creator c) { creators_[name] = std::move(c); }
    /// Cartella per le chiavi API e per ricordare che la scheda grafica ha chiuso il programma. Senza, non si conserva nulla.
    void setStateDir(const std::filesystem::path& dir) { gpuMarker_ = dir / "scheda-grafica.prova"; keys_ = dir / "chiavi-api.dat"; }
    [[nodiscard]] const std::filesystem::path& gpuMarker() const { return gpuMarker_; }
    [[nodiscard]] const std::filesystem::path& keys() const { return keys_; }
    /// Lancia AiError se il nome è sconosciuto o l'indirizzo non è ammesso.
    [[nodiscard]] std::unique_ptr<IAiBackend> create(const std::string& name, const Endpoint& e) const;
private:
    std::map<std::string, Creator> creators_;
    std::filesystem::path gpuMarker_, keys_;
};
} // namespace hc::ai
