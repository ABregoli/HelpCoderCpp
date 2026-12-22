#pragma once
#include <chrono>
#include <filesystem>
#include <stop_token>
#include <string>
#include <vector>
namespace hc::util {
struct ProcessResult { int exitCode = -1; std::string output; bool timedOut = false, cancelled = false; };
/// Esegue un programma senza interprete dei comandi e ne raccoglie stdout e stderr.
/// Lancia std::runtime_error se il programma non si avvia. Allo stop o alla scadenza il processo viene terminato.
ProcessResult runProcess(const std::vector<std::string>& args, const std::filesystem::path& workingDir,
                         std::chrono::milliseconds timeout, std::stop_token st = {});
} // namespace hc::util
