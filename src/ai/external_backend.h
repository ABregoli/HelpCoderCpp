#pragma once
#include <memory>

#include "ai/backend.h"
namespace hc::ai {
/// API esterna compatibile con OpenAI. Ogni richiesta invia codice al server indicato in e.url: la usa solo chi ha il consenso dell'utente.
std::unique_ptr<IAiBackend> makeExternalBackend(const BackendFactory::Endpoint& e);
} // namespace hc::ai
