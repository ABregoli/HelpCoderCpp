#pragma once
/// @file secret.h
/// File leggibili solo dall'utente che li ha scritti.
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
namespace hc::util {
/// Su Windows cifra con DPAPI, legata all'account; altrove limita i permessi del file. Lancia std::runtime_error.
void writeSecret(const std::filesystem::path& p, std::string_view text);
/// nullopt se il file manca o non è decifrabile da questo utente.
std::optional<std::string> readSecret(const std::filesystem::path& p);
} // namespace hc::util
