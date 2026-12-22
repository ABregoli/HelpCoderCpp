#pragma once
#include <chrono>
#include <filesystem>
#include <memory>
#include <stop_token>
#include <string>
#include <vector>
namespace hc::util {
struct ProcessResult { int exitCode = -1; std::string output; bool timedOut = false, cancelled = false; };
/// Esegue un programma senza interprete dei comandi e ne raccoglie stdout e stderr.
/// Lancia std::runtime_error se il programma non si avvia. Allo stop o alla scadenza il processo viene terminato.
ProcessResult runProcess(const std::vector<std::string>& args, const std::filesystem::path& workingDir,
                         std::chrono::milliseconds timeout, std::stop_token st = {});

/// Programma che resta in esecuzione finché l'oggetto esiste. Termina anche se il programma principale
/// si interrompe. Su Linux termina con il thread che lo ha creato, che deve quindi durare quanto l'oggetto.
class ChildProcess {
public:
    /// stdout e stderr finiscono in logFile, svuotato a ogni avvio. Lancia std::runtime_error se il programma non si avvia.
    ChildProcess(const std::vector<std::string>& args, const std::filesystem::path& logFile);
    /// Chiude il programma e gli eventuali processi figli.
    ~ChildProcess();
    ChildProcess(const ChildProcess&) = delete;
    ChildProcess& operator=(const ChildProcess&) = delete;
    [[nodiscard]] bool running() const;
    /// Codice di uscita, -1 se è ancora in esecuzione o è stato interrotto.
    [[nodiscard]] int exitCode() const;
private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
} // namespace hc::util
