#pragma once
/// @file editor_server.h
/// Collegamento con gli editor: protocollo JSON a righe su 127.0.0.1 (vedi docs/PROTOCOLLO_EDITOR.md).
#include <atomic>
#include <chrono>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "core/types.h"
#include "integration/inline_text.h"
#include "integration/socket.h"

namespace hc::integration {

/// Sostituzione di righe intere: [startLine, endLine) in base 0, come nei protocolli degli editor.
struct LineEdit { int startLine = 0, endLine = 0; std::string text; };
/// La più piccola sostituzione di righe che trasforma before in after.
LineEdit minimalEdit(const std::string& before, const std::string& after);

/// Apply: scrivi la modifica mostrata per intero. Review: apri il confronto. Dismiss: rifiuta.
enum class InlineAction { Apply, Review, Dismiss };

/// Richiesta di completare il codice nel punto del cursore.
struct CompletionQuery {
    std::int64_t client = 0, id = 0;  ///< id scelto dall'editor
    std::string path, before, after;
};

/// Accetta solo client dello stesso computer che conoscono il token.
class EditorServer {
public:
    static constexpr int kProtocol = 1;
    /// Chiamate dal thread del server: non devono bloccare. I percorsi sono normalizzati.
    struct Callbacks {
        std::function<void(const std::string& path, std::string text, std::int64_t version, int cursorLine)> buffer;
        std::function<void(const std::string& path)> closed;
        std::function<void(const std::string& path, int line)> cursor;
        std::function<void(const std::string& path)> analyze;
        std::function<void(int count)> clients;
        std::function<std::string()> project;
        /// L'utente ha scelto un comando su un suggerimento mostrato nell'editor.
        std::function<void(std::int64_t suggestion, InlineAction action)> act;
        /// Vale solo l'ultima richiesta di ogni editor. Si risponde con completed().
        std::function<void(CompletionQuery)> complete{};
    };
    using EditDone = std::function<void(bool ok, const std::string& error)>;

    explicit EditorServer(Callbacks cb) : cb_(std::move(cb)) {}
    ~EditorServer() { stop(); }
    EditorServer(const EditorServer&) = delete;
    EditorServer& operator=(const EditorServer&) = delete;

    /// Lancia std::runtime_error se la porta non è disponibile.
    void start(int port, std::string token);
    void stop();
    [[nodiscard]] bool running() const { return thread_.joinable(); }
    [[nodiscard]] int port() const { return port_; }
    [[nodiscard]] int clientCount() const { return count_; }

    /// true se il file è aperto in un editor collegato.
    [[nodiscard]] bool owns(const std::string& path) const;
    /// Chiede all'editor di sostituire base con next. L'editor rifiuta se nel frattempo il testo è cambiato.
    /// done viene chiamata una sola volta, anche in caso di scollegamento o mancata risposta.
    void applyEdit(const std::string& path, const std::string& base, const std::string& next, EditDone done);
    /// Mostra i suggerimenti nell'editor che ha aperto il file; inlined sono quelli accanto al codice.
    void publish(const std::string& path, const std::vector<Suggestion>& suggestions, const std::vector<InlineText>& inlined = {});

    /// Risponde a una CompletionQuery; text vuoto se non c'è nulla da proporre.
    void completed(const CompletionQuery& q, const std::string& text);

private:
    struct Client { Socket socket; std::string in, out; bool trusted = false, drop = false; std::chrono::steady_clock::time_point since; };
    struct Buffer { std::int64_t client = 0; std::string rawPath, hash; std::int64_t version = 0; std::map<std::int64_t, bool> inlined; };  ///< inlined: suggerimento -> modifica completa
    struct PendingEdit { std::int64_t client = 0; EditDone done; std::chrono::steady_clock::time_point deadline; };
    void run(std::stop_token st);
    void handle(std::int64_t id, Client& c, const std::string& line);
    void disconnect(std::int64_t id);
    void finishEdits(const std::function<bool(const PendingEdit&)>& which, const std::string& error);

    Callbacks cb_;
    std::string token_;
    int port_ = 0;
    std::atomic<int> count_{0};
    Socket listener_;
    mutable std::mutex mutex_;                       ///< protegge i campi seguenti
    std::map<std::int64_t, Client> clients_;
    std::map<std::string, Buffer> buffers_;
    std::map<std::int64_t, PendingEdit> edits_;
    std::int64_t next_ = 1;
    std::jthread thread_;
};

/// Token casuale; lo legge o lo crea nel file indicato, insieme alla porta, per le estensioni degli editor.
std::string prepareConnectionFile(const std::string& file, int port);
} // namespace hc::integration
