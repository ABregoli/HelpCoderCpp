#pragma once
/// @file logging.h
/// Log locale su file rotante. Livelli: TRACE, DEBUG, INFO, WARNING, ERROR, CRITICAL.
#include <filesystem>
#include <memory>
#include <string_view>

#include <spdlog/spdlog.h>

namespace hc::log {
/// Apre il file di log e lo imposta come destinazione. Senza init i messaggi vanno su stderr da WARNING in su.
void init(const std::filesystem::path& file, std::string_view level);
/// Cambia il livello minimo; un nome sconosciuto equivale a INFO.
void setLevel(std::string_view level);
std::shared_ptr<spdlog::logger> get();
void shutdown();
} // namespace hc::log
