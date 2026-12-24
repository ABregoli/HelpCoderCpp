#include "openai_stream.h"

namespace hc::ai {
using nlohmann::json;

json parseObject(std::string_view text) {
    auto j = json::parse(text, nullptr, false);
    if (!j.is_object()) throw AiError(AiError::Kind::BadResponse, "Risposta del server AI non comprensibile");
    if (const auto it = j.find("error"); it != j.end() && !it->is_null()) {
        const auto msg = it->is_string() ? it->get<std::string>() : it->is_object() ? it->value("message", it->dump()) : it->dump();
        throw AiError(AiError::Kind::BadResponse, "Errore del server AI: " + msg);
    }
    return j;
}
nlohmann::ordered_json messagesJson(const ChatRequest& r) {
    auto a = nlohmann::ordered_json::array();
    for (const auto& m : r.messages) a.push_back({{"role", m.role}, {"content", util::sanitizeUtf8(m.content)}});
    return a;
}
std::vector<std::string> modelIds(std::string_view response) {
    std::vector<std::string> out;
    const auto j = parseObject(response);
    for (const auto& m : j.value("data", json::array())) out.push_back(m.value("id", ""));
    return out;
}
void OpenAiStream::line(std::string_view l) {
    if (!l.starts_with("data:")) { if (l.starts_with("{")) parseObject(l); return; }
    l = util::trim(l.substr(5));
    if (l == "[DONE]") { done = true; return; }
    const auto j = parseObject(l);
    if (const auto u = j.find("usage"); u != j.end() && u->is_object()) {
        result.promptTokens = u->value("prompt_tokens", 0);
        result.outputTokens = u->value("completion_tokens", 0);
    }
    const auto choices = j.find("choices");
    if (choices == j.end() || !choices->is_array() || choices->empty()) return;
    const auto& c = (*choices)[0];
    if (const auto d = c.find("delta"); d != c.end() && d->is_object())
        if (const auto t = d->find("content"); t != d->end() && t->is_string()) {
            const auto part = t->get<std::string>();
            result.text += part;
            if (onChunk_ && !part.empty()) onChunk_(part);
        }
    if (const auto f = c.find("finish_reason"); f != c.end() && f->is_string()) { done = true; result.truncated = *f == "length"; }
}
void OpenAiStream::feed(std::string_view data) {
    pending_.append(data);
    std::size_t from = 0;
    for (std::size_t nl; (nl = pending_.find('\n', from)) != std::string::npos; from = nl + 1)
        if (const auto l = util::trim(std::string_view(pending_).substr(from, nl - from)); !l.empty()) line(l);
    pending_.erase(0, from);
}
} // namespace hc::ai
