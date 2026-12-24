#include "utils/secret.h"

#include <stdexcept>

#include "utils/file_util.h"
#ifdef _WIN32
#include <windows.h>
#include <dpapi.h>
#endif

namespace hc::util {
#ifdef _WIN32
namespace {
DATA_BLOB blob(std::string_view s) { return {static_cast<DWORD>(s.size()), reinterpret_cast<BYTE*>(const_cast<char*>(s.data()))}; }
/// Copia il risultato e libera la memoria di Windows, cancellandone prima il contenuto.
std::string take(DATA_BLOB& b) {
    std::string s(reinterpret_cast<const char*>(b.pbData), b.cbData);
    SecureZeroMemory(b.pbData, b.cbData);
    LocalFree(b.pbData);
    return s;
}
} // namespace
void writeSecret(const std::filesystem::path& p, std::string_view text) {
    auto in = blob(text);
    DATA_BLOB out{};
    if (!CryptProtectData(&in, L"HelpCoderCpp", nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &out)) throw std::runtime_error("Windows non ha cifrato i dati (errore " + std::to_string(GetLastError()) + ")");
    writeFileAtomic(p, take(out));
}
std::optional<std::string> readSecret(const std::filesystem::path& p) {
    const auto data = readFile(p);
    if (!data || data->empty()) return std::nullopt;
    auto in = blob(*data);
    DATA_BLOB out{};
    if (!CryptUnprotectData(&in, nullptr, nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &out)) return std::nullopt;
    return take(out);
}
#else
void writeSecret(const std::filesystem::path& p, std::string_view text) {
    namespace fs = std::filesystem;
    // Il contenuto si scrive in una cartella già chiusa agli altri utenti, poi si sposta.
    auto dir = p;
    dir += ".d";
    fs::create_directories(dir);
    fs::permissions(dir, fs::perms::owner_all);
    const auto tmp = dir / p.filename();
    writeFileAtomic(tmp, text);
    fs::permissions(tmp, fs::perms::owner_read | fs::perms::owner_write);
    fs::rename(tmp, p);
    fs::remove(dir);
}
std::optional<std::string> readSecret(const std::filesystem::path& p) { return readFile(p); }
#endif
} // namespace hc::util
