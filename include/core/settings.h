#pragma once
/// @file settings.h
/// Configurazione dell'applicazione, letta e scritta in JSON.
#include <array>
#include <filesystem>
#include <map>
#include <string>
#include <vector>

#include "core/types.h"

namespace hc {

/// Impegno richiesto al modello; il router sceglie il livello in base alla richiesta.
enum class ModelTier { Fast, Medium, Advanced, Embedding };
std::string_view toString(ModelTier) noexcept;

/// Backend che carica un file GGUF nel programma con la libreria llama.cpp, senza server.
inline constexpr std::string_view kLocalLlama = "llamacpp-local";

/// Backend che invia le richieste a un'API compatibile con OpenAI, anche fuori da questo computer.
inline constexpr std::string_view kExternalApi = "external";

/// Valori di ModelSettings::llamaDevice; ogni altro è il nome di una scheda grafica.
inline constexpr std::string_view kGpuAuto = "auto", kGpuNone = "cpu";

/// Contenuto di models.json.
struct ModelSettings {
    std::string backend{kLocalLlama};                      ///< chiave registrata in BackendFactory
    std::map<std::string, std::string> urls{{"ollama", "http://127.0.0.1:11434"}, {"llamacpp", "http://127.0.0.1:8080"}, {std::string(kExternalApi), "https://api.openai.com/v1"}};
    std::string fast = "qwen2.5-coder:1.5b";
    std::string medium = "qwen2.5-coder:7b";
    std::string advanced = "qwen2.5-coder:14b";
    std::string embedding;                                 ///< vuoto = vettori lessicali calcolati localmente
    std::string llamaModel;                                ///< file .gguf caricato da kLocalLlama
    std::string llamaDevice{kGpuAuto};                     ///< dove eseguirlo
    std::string externalFast, externalMedium, externalAdvanced;  ///< modelli di kExternalApi
    std::string externalApproved;                          ///< indirizzo a cui l'utente ha accettato di inviare il codice
    double temperature = 0.2;
    int contextSize = 8192;
    int maxOutputTokens = 2048;
    int timeoutSeconds = 180;

    [[nodiscard]] bool inProcess() const { return backend == kLocalLlama; }
    [[nodiscard]] bool external() const { return backend == kExternalApi; }
    /// Con kLocalLlama ogni livello usa il file caricato e non c'è un modello per la ricerca semantica;
    /// con kExternalApi quella ricerca resta su questo computer.
    [[nodiscard]] std::string model(ModelTier t) const;
    [[nodiscard]] std::string url() const;
    bool operator==(const ModelSettings&) const = default;
};

enum class DashboardMode { Full, Compact, Mini };
enum class DockSide { None, Left, Right, Top, Bottom };

struct WindowSettings {
    int x = -1, y = -1, w = 1240, h = 800;  ///< x,y = -1: centrata
    int monitor = 0;
    DashboardMode mode = DashboardMode::Full;
    DockSide dock = DockSide::None;
    bool alwaysOnTop = false;
    bool closeToTray = true;
    int sideWidth = 460;     ///< pannello suggerimenti
    int bottomHeight = 210;  ///< pannello analisi
    std::string theme = "dark";
    bool operator==(const WindowSettings&) const = default;
};

/// Contenuto di settings.json.
struct Settings {
    std::string lastProject;
    // Analisi
    bool analyzeWhileTyping = true;
    bool analyzeOnPause = true;
    bool analyzeOnFunctionClosed = true;
    int debounceMs = 900;
    int typingIntervalMs = 2500;  ///< intervallo minimo fra due analisi durante la digitazione
    int pollIntervalMs = 700;     ///< solo per il monitoraggio a scansione
    AnalysisDepth depth = AnalysisDepth::Standard;
    bool predictive = true;
    bool aiEnabled = true;
    bool clangTidyEnabled = true;
    std::string clangTidyPath = "clang-tidy";
    std::string clangTidyChecks = "-*,clang-diagnostic-*,clang-analyzer-*,bugprone-*,concurrency-*,performance-*";
    int verbosity = 1;  ///< 0 sintetico, 1 normale, 2 dettagliato
    std::array<bool, kCategoryCount> categories{true, true, true, true, true, true, true, true, true, true, true};
    std::vector<std::string> excludedDirs{"build*", "out", ".git", ".vs", "third_party", "external", "node_modules", "_deps", "cmake-build-*"};
    std::vector<std::string> excludedFiles;
    std::string language = "it";  ///< it oppure en
    // Apprendimento
    bool learningEnabled = true;
    bool rememberPreferences = true;
    std::vector<std::string> learningExcludedProjects;
    // Rete e integrazione
    bool networkEnabled = true;   ///< false: nessun socket, nemmeno verso localhost
    bool editorServerEnabled = true;
    int editorPort = 47831;
    bool inlineSuggestions = true;   ///< testo semitrasparente accanto al codice, negli editor collegati
    bool realtimeCode = true;        ///< completamento del codice mentre si scrive, negli editor collegati
    std::string logLevel = "info";
    WindowSettings window;
    ModelSettings models;

    [[nodiscard]] bool categoryEnabled(Category c) const { return categories[static_cast<std::size_t>(c)]; }
    /// Riporta i valori numerici negli intervalli ammessi.
    void clamp();
    bool operator==(const Settings&) const = default;
};

/// Legge e salva settings.json e models.json in una directory.
class SettingsStore {
public:
    explicit SettingsStore(std::filesystem::path dir);
    /// Valori mancanti o di tipo sbagliato restano ai default. Un file illeggibile viene
    /// conservato con estensione .bak e segnalato in warnings().
    Settings load();
    /// Lancia std::runtime_error se la scrittura non riesce.
    void save(const Settings& s) const;
    [[nodiscard]] const std::vector<std::string>& warnings() const noexcept { return warnings_; }
    [[nodiscard]] const std::filesystem::path& directory() const noexcept { return dir_; }
private:
    std::filesystem::path dir_;
    std::vector<std::string> warnings_;
};

} // namespace hc
