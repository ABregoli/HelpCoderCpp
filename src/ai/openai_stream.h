#pragma once
/// @file openai_stream.h
/// Lettura delle risposte compatibili con OpenAI, comune a llama-server e alle API esterne. Uso interno al modulo.
#include <functional>
#include <string>
#include <string_view>

#include <nlohmann/json.hpp>

#include "ai/backend.h"
#include "utils/string_util.h"

namespace hc::ai {
/// Lancia AiError se il testo non è un oggetto JSON o riporta un errore del server.
nlohmann::json parseObject(std::string_view text);
nlohmann::ordered_json messagesJson(const ChatRequest& r);
std::vector<std::string> modelIds(std::string_view response);

/// Eventi SSE di /chat/completions, una riga per volta.
class OpenAiStream {
public:
    explicit OpenAiStream(std::function<void(const std::string&)> onChunk) : onChunk_(std::move(onChunk)) {}
    void line(std::string_view l);
    /// Pezzi di risposta tagliati in qualsiasi punto.
    void feed(std::string_view data);
    void end() { if (const auto l = util::trim(pending_); !l.empty()) line(std::string(l)); pending_.clear(); }
    ChatResult result;
    bool done = false;
private:
    std::function<void(const std::string&)> onChunk_;
    std::string pending_;
};
} // namespace hc::ai
