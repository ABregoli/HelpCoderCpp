#pragma once
/// @file file_util.h
/// Accesso ai file. Le stringhe di percorso sono sempre UTF-8 con '/'.
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
namespace hc::util {
std::filesystem::path toPath(std::string_view utf8);
std::string fromPath(const std::filesystem::path& p);
/// Percorso assoluto normalizzato (weakly_canonical) in UTF-8. Su Windows la lettera di unità è maiuscola.
std::string normalizePath(const std::filesystem::path& p);
/// Legge tutto il file in binario; nullopt se non leggibile o oltre maxBytes.
std::optional<std::string> readFile(const std::filesystem::path& p, std::uintmax_t maxBytes = 16u * 1024 * 1024);
/// Scrive su un file temporaneo e poi lo sostituisce, così un errore non lascia file a metà. Lancia in caso di errore.
void writeFileAtomic(const std::filesystem::path& p, std::string_view data);
/// true se p è dentro root dopo la risoluzione di "..", link simbolici compresi.
bool isInside(const std::filesystem::path& root, const std::filesystem::path& p);
/// Valore di una variabile d'ambiente come percorso.
std::optional<std::filesystem::path> environmentPath(const char* name);
/// Cartella dati dell'utente: %APPDATA%/HelpCoderCpp, ~/.config/HelpCoderCpp oppure $HELPCODER_HOME.
std::filesystem::path userDataDir();
/// Cartella dei modelli scaricati: %LOCALAPPDATA%/HelpCoderCpp/models, così i file grandi non seguono il profilo mobile.
std::filesystem::path modelsDir();
std::filesystem::path executableDir();
/// Estensione C o C++ riconosciuta.
bool isCppFile(const std::filesystem::path& p);
bool isHeaderFile(const std::filesystem::path& p);
} // namespace hc::util
