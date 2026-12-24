#include <algorithm>

#include <nlohmann/json.hpp>

#include "ai/api_http.h"
#include "utils/secret.h"

namespace hc::ai {
using nlohmann::json;
namespace {
json readAll(const std::filesystem::path& file) {
    const auto text = util::readSecret(file);
    auto j = text ? json::parse(*text, nullptr, false) : json();
    return j.is_object() ? j : json::object();
}
} // namespace
std::string ApiKeys::get(const std::string& origin) const {
    if (file_.empty()) return {};
    const auto j = readAll(file_);
    const auto it = j.find(origin);
    return it != j.end() && it->is_string() ? it->get<std::string>() : std::string{};
}
void ApiKeys::set(const std::string& origin, const std::string& key) const {
    auto j = readAll(file_);
    if (key.empty()) { if (!j.erase(origin)) return; }
    else j[origin] = key;
    util::writeSecret(file_, j.dump());
}
bool ApiKeys::valid(std::string_view key) { return !key.empty() && key.size() <= 4096 && std::ranges::all_of(key, [](unsigned char c) { return c > ' ' && c <= '~'; }); }
} // namespace hc::ai
