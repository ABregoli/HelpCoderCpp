#pragma once
#include <cstdint>
#include <filesystem>
#include <stop_token>
#include <string>
#include <string_view>
namespace hc::util {
/// SHA-256 in esadecimale minuscolo.
std::string sha256(std::string_view data);
/// SHA-256 di un file di qualsiasi dimensione; vuoto se non è leggibile o se viene annullato.
std::string sha256File(const std::filesystem::path& file, std::stop_token st = {});
/// FNV-1a a 64 bit, per tabelle e vettori locali (non per verifiche di integrità).
constexpr std::uint64_t fnv1a(std::string_view s) noexcept {
    std::uint64_t h = 14695981039346656037ull;
    for (const char c : s) { h ^= static_cast<unsigned char>(c); h *= 1099511628211ull; }
    return h;
}
} // namespace hc::util
