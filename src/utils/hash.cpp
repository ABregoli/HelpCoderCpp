#include "utils/hash.h"

#include <array>
#include <bit>
#include <cstring>
#include <fstream>
#include <vector>

namespace hc::util {
namespace {
constexpr std::array<std::uint32_t, 64> K{
    0x428a2f98,0x71374491,0xb5c0fbcf,0xe9b5dba5,0x3956c25b,0x59f111f1,0x923f82a4,0xab1c5ed5,0xd807aa98,0x12835b01,0x243185be,
    0x550c7dc3,0x72be5d74,0x80deb1fe,0x9bdc06a7,0xc19bf174,0xe49b69c1,0xefbe4786,0x0fc19dc6,0x240ca1cc,0x2de92c6f,0x4a7484aa,
    0x5cb0a9dc,0x76f988da,0x983e5152,0xa831c66d,0xb00327c8,0xbf597fc7,0xc6e00bf3,0xd5a79147,0x06ca6351,0x14292967,0x27b70a85,
    0x2e1b2138,0x4d2c6dfc,0x53380d13,0x650a7354,0x766a0abb,0x81c2c92e,0x92722c85,0xa2bfe8a1,0xa81a664b,0xc24b8b70,0xc76c51a3,
    0xd192e819,0xd6990624,0xf40e3585,0x106aa070,0x19a4c116,0x1e376c08,0x2748774c,0x34b0bcb5,0x391c0cb3,0x4ed8aa4a,0x5b9cca4f,
    0x682e6ff3,0x748f82ee,0x78a5636f,0x84c87814,0x8cc70208,0x90befffa,0xa4506ceb,0xbef9a3f7,0xc67178f2};

void block(std::array<std::uint32_t, 8>& h, const unsigned char* p) {
    std::array<std::uint32_t, 64> w{};
    for (std::size_t i = 0; i < 16; ++i)
        w[i] = (std::uint32_t{p[i*4]} << 24) | (std::uint32_t{p[i*4+1]} << 16) | (std::uint32_t{p[i*4+2]} << 8) | p[i*4+3];
    for (std::size_t i = 16; i < 64; ++i) {
        const auto s0 = std::rotr(w[i-15], 7) ^ std::rotr(w[i-15], 18) ^ (w[i-15] >> 3);
        const auto s1 = std::rotr(w[i-2], 17) ^ std::rotr(w[i-2], 19) ^ (w[i-2] >> 10);
        w[i] = w[i-16] + s0 + w[i-7] + s1;
    }
    auto v = h;
    for (std::size_t i = 0; i < 64; ++i) {
        const auto s1 = std::rotr(v[4], 6) ^ std::rotr(v[4], 11) ^ std::rotr(v[4], 25);
        const auto t1 = v[7] + s1 + ((v[4] & v[5]) ^ (~v[4] & v[6])) + K[i] + w[i];
        const auto s0 = std::rotr(v[0], 2) ^ std::rotr(v[0], 13) ^ std::rotr(v[0], 22);
        const auto t2 = s0 + ((v[0] & v[1]) ^ (v[0] & v[2]) ^ (v[1] & v[2]));
        v = {t1 + t2, v[0], v[1], v[2], v[3] + t1, v[4], v[5], v[6]};
    }
    for (std::size_t i = 0; i < 8; ++i) h[i] += v[i];
}
constexpr std::array<std::uint32_t, 8> kInitial{0x6a09e667,0xbb67ae85,0x3c6ef372,0xa54ff53a,0x510e527f,0x9b05688c,0x1f83d9ab,0x5be0cd19};

/// Elabora i blocchi interi e restituisce i byte rimasti.
std::string_view blocks(std::array<std::uint32_t, 8>& h, std::string_view data) {
    for (; data.size() >= 64; data.remove_prefix(64)) block(h, reinterpret_cast<const unsigned char*>(data.data()));
    return data;
}
std::string finish(std::array<std::uint32_t, 8>& h, std::string_view rest, std::uint64_t totalBytes) {
    std::array<unsigned char, 128> tail{};
    if (!rest.empty()) std::memcpy(tail.data(), rest.data(), rest.size());
    tail[rest.size()] = 0x80;
    const std::size_t total = rest.size() < 56 ? 64 : 128;
    const std::uint64_t bits = totalBytes * 8;
    for (std::size_t i = 0; i < 8; ++i) tail[total - 1 - i] = static_cast<unsigned char>(bits >> (8 * i));
    block(h, tail.data());
    if (total == 128) block(h, tail.data() + 64);
    static constexpr char hex[] = "0123456789abcdef";
    std::string out;
    out.reserve(64);
    for (const auto x : h)
        for (int s = 28; s >= 0; s -= 4) out += hex[(x >> s) & 15u];
    return out;
}
} // namespace

std::string sha256(std::string_view data) {
    auto h = kInitial;
    return finish(h, blocks(h, data), data.size());
}
std::string sha256File(const std::filesystem::path& file, std::stop_token st) {
    std::ifstream in(file, std::ios::binary);
    if (!in) return {};
    auto h = kInitial;
    std::vector<char> buf(1u << 20);  // multiplo di 64: resta qualcosa solo alla fine
    std::uint64_t total = 0;
    for (;;) {
        if (st.stop_requested()) return {};
        in.read(buf.data(), static_cast<std::streamsize>(buf.size()));
        const auto n = static_cast<std::size_t>(in.gcount());
        total += n;
        const auto rest = blocks(h, {buf.data(), n});
        if (n < buf.size()) return in.bad() ? std::string{} : finish(h, rest, total);
    }
}
} // namespace hc::util
