#include "utils/file_util.h"

#include <array>
#include <atomic>
#include <cstdlib>
#include <fstream>
#include <stdexcept>

#include "utils/string_util.h"

#ifdef _WIN32
#include <windows.h>
#else
#include <unistd.h>
#endif

namespace hc::util {
namespace fs = std::filesystem;

fs::path toPath(std::string_view s) { return fs::path(std::u8string(reinterpret_cast<const char8_t*>(s.data()), s.size())); }

std::string fromPath(const fs::path& p) {
    const auto u = p.generic_u8string();
    return {reinterpret_cast<const char*>(u.data()), u.size()};
}

std::string normalizePath(const fs::path& p) {
    std::error_code ec;
    auto c = fs::weakly_canonical(p, ec);
    if (ec) c = fs::absolute(p, ec).lexically_normal();
    auto s = fromPath(c);
    if (s.size() >= 2 && s[1] == ':' && s[0] >= 'a' && s[0] <= 'z') s[0] = static_cast<char>(s[0] - 'a' + 'A');
    while (s.size() > 3 && s.back() == '/') s.pop_back();
    return s;
}

std::optional<std::string> readFile(const fs::path& p, std::uintmax_t maxBytes) {
    std::error_code ec;
    if (!fs::is_regular_file(p, ec)) return std::nullopt;
    const auto size = fs::file_size(p, ec);
    if (ec || size > maxBytes) return std::nullopt;
    std::ifstream in(p, std::ios::binary);
    if (!in) return std::nullopt;
    std::string data(static_cast<std::size_t>(size), '\0');
    in.read(data.data(), static_cast<std::streamsize>(size));
    data.resize(static_cast<std::size_t>(in.gcount()));
    return data;
}

void writeFileAtomic(const fs::path& p, std::string_view data) {
    static std::atomic<unsigned> counter{0};
    if (p.has_parent_path()) fs::create_directories(p.parent_path());
    // Un link simbolico va seguito: rename() sostituirebbe il link invece del file.
    std::error_code ec;
    fs::path target = p;
    if (fs::is_symlink(p, ec)) target = fs::canonical(p);
    fs::path tmp = target;
    tmp += ".hctmp" + std::to_string(counter++);
    try {
        {
            std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
            if (!out) throw std::runtime_error("impossibile creare " + fromPath(tmp));
            out.write(data.data(), static_cast<std::streamsize>(data.size()));
            out.close();
            if (!out) throw std::runtime_error("scrittura non riuscita: " + fromPath(tmp));
        }
        if (fs::exists(target, ec)) fs::permissions(tmp, fs::status(target).permissions(), ec);
#ifdef _WIN32
        // ReplaceFile conserva attributi e ACL del file esistente.
        if (fs::exists(target, ec)) {
            if (!ReplaceFileW(target.c_str(), tmp.c_str(), nullptr, REPLACEFILE_IGNORE_MERGE_ERRORS, nullptr, nullptr))
                fs::rename(tmp, target);
        } else fs::rename(tmp, target);
#else
        fs::rename(tmp, target);
#endif
    } catch (...) {
        fs::remove(tmp, ec);
        throw;
    }
}

bool isInside(const fs::path& root, const fs::path& p) {
    std::error_code ec;
    const auto r = fs::weakly_canonical(root, ec);
    if (ec) return false;
    const auto c = fs::weakly_canonical(p, ec);
    if (ec) return false;
#ifdef _WIN32
    const auto a = toLower(fromPath(r)), b = toLower(fromPath(c));
#else
    const auto a = fromPath(r), b = fromPath(c);
#endif
    return b == a || (b.starts_with(a) && (a.ends_with('/') || b[a.size()] == '/'));
}

std::optional<fs::path> environmentPath(const char* name) {
#ifdef _WIN32
    const std::wstring wide(name, name + std::char_traits<char>::length(name));
    std::array<wchar_t, 32768> buf{};
    const auto len = GetEnvironmentVariableW(wide.c_str(), buf.data(), static_cast<DWORD>(buf.size()));
    if (len == 0 || len >= buf.size()) return std::nullopt;
    return fs::path(buf.data());
#else
    const char* v = std::getenv(name);
    return v ? std::optional<fs::path>(v) : std::nullopt;
#endif
}

fs::path userDataDir() {
    if (const auto h = environmentPath("HELPCODER_HOME")) return *h;
#ifdef _WIN32
    if (const auto a = environmentPath("APPDATA")) return *a / "HelpCoderCpp";
#else
    if (const auto x = environmentPath("XDG_CONFIG_HOME")) return *x / "HelpCoderCpp";
    if (const auto h = environmentPath("HOME")) return *h / ".config" / "HelpCoderCpp";
#endif
    return fs::current_path() / "HelpCoderCpp-data";
}
fs::path modelsDir() {
    if (const auto h = environmentPath("HELPCODER_HOME")) return *h / "models";
    if (const auto l = environmentPath("LOCALAPPDATA")) return *l / "HelpCoderCpp" / "models";
    return userDataDir() / "models";
}

fs::path executableDir() {
#ifdef _WIN32
    std::array<wchar_t, 32768> buf{};
    GetModuleFileNameW(nullptr, buf.data(), static_cast<DWORD>(buf.size()));
    return fs::path(buf.data()).parent_path();
#else
    std::error_code ec;
    const auto p = fs::read_symlink("/proc/self/exe", ec);
    return ec ? fs::current_path() : p.parent_path();
#endif
}

bool isHeaderFile(const fs::path& p) {
    const auto e = toLower(fromPath(p.extension()));
    return e == ".h" || e == ".hpp" || e == ".hh" || e == ".hxx" || e == ".inl" || e == ".ipp";
}
bool isCppFile(const fs::path& p) {
    const auto e = toLower(fromPath(p.extension()));
    return isHeaderFile(p) || e == ".cpp" || e == ".cc" || e == ".cxx" || e == ".c" || e == ".ixx" || e == ".cppm";
}
} // namespace hc::util
