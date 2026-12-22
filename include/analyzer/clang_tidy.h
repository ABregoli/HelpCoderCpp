#pragma once
/// @file clang_tidy.h
/// Analisi semantica con clang-tidy, anche sul contenuto non ancora salvato.
#include <filesystem>
#include <stop_token>
#include <string>
#include <vector>
#include "core/types.h"
namespace hc::analyzer {
struct ClangTidyOptions {
    std::string executable = "clang-tidy", checks, language = "it";
    std::filesystem::path projectRoot, scratchDir;  ///< scratchDir: cartella per i file temporanei
    int timeoutSeconds = 90;
};
struct ClangTidyResult {
    std::vector<Suggestion> suggestions;
    std::string note;        ///< avviso per l'utente, per esempio un header mancante
    bool available = true;   ///< false se l'eseguibile non si avvia
    bool cancelled = false;
};
/// compile_commands.json nella radice o in una cartella di build; vuoto se assente.
std::filesystem::path findCompileDatabase(const std::filesystem::path& root);
/// Bloccante: va chiamata dal thread dedicato. Il file del progetto non viene mai modificato.
ClangTidyResult runClangTidy(const SnapshotPtr& snapshot, const ClangTidyOptions& o, std::stop_token st);
/// Interpreta il testo prodotto da clang-tidy.
std::vector<Suggestion> parseClangTidy(const std::string& output, const SnapshotPtr& snapshot, const std::string& language, std::string* note = nullptr);
} // namespace hc::analyzer
