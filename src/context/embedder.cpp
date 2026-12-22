#include <algorithm>
#include <cmath>
#include <map>
#include <set>

#include "context/context_manager.h"
#include "utils/hash.h"
#include "utils/string_util.h"

namespace hc::context {
namespace {
void normalize(std::vector<float>& v) {
    double n = 0;
    for (const float x : v) n += static_cast<double>(x) * x;
    if (n > 0) for (float& x : v) x = static_cast<float>(x / std::sqrt(n));
}
} // namespace

std::vector<std::vector<float>> LexicalEmbedder::embed(const std::vector<std::string>& texts, std::stop_token) {
    static const std::set<std::string, std::less<>> common{"int", "const", "auto", "return", "if", "else", "for", "while", "void", "std", "bool", "char", "class", "struct", "public",
                                                           "private", "namespace", "static", "true", "false", "nullptr", "this", "include", "size", "string", "unsigned", "double", "float", "break", "case"};
    std::vector<std::vector<float>> out;
    for (const auto& t : texts) {
        std::map<std::string, int> tf;
        for (const auto id : util::identifiers(t)) {
            const auto words = util::identifierWords(id);
            for (const auto& w : words) if (w.size() > 1 && !common.contains(w)) ++tf[w];
            if (words.size() > 1) tf[util::toLower(id)] += 2;  // il nome intero è più indicativo delle singole parole
        }
        std::vector<float> v(kDimensions, 0.f);
        for (const auto& [w, n] : tf) {
            const auto h = util::fnv1a(w);
            v[h % kDimensions] += static_cast<float>(((h >> 32) & 1 ? 1.0 : -1.0) * (1.0 + std::log(n)));
        }
        normalize(v);
        out.push_back(std::move(v));
    }
    return out;
}
std::vector<std::vector<float>> ModelEmbedder::embed(const std::vector<std::string>& texts, std::stop_token st) {
    std::vector<std::vector<float>> out;
    constexpr std::size_t kBatch = 16;
    for (std::size_t i = 0; i < texts.size(); i += kBatch) {
        const std::vector<std::string> part(texts.begin() + static_cast<std::ptrdiff_t>(i), texts.begin() + static_cast<std::ptrdiff_t>(std::min(texts.size(), i + kBatch)));
        for (auto& v : f_(part, st)) { normalize(v); out.push_back(std::move(v)); }
    }
    if (out.size() != texts.size()) throw std::runtime_error("il modello per la ricerca semantica non ha restituito tutti i vettori");
    return out;
}
} // namespace hc::context
