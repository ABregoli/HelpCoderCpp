#pragma once
#include <filesystem>
#include <functional>
#include <string>
#include <vector>
namespace hc {
/// Decide quali file del progetto si possono leggere. Nulla fuori dalla radice è mai ammesso.
class ProjectFilter {
public:
    ProjectFilter() = default;
    ProjectFilter(std::filesystem::path root, std::vector<std::string> excludedDirs, std::vector<std::string> excludedFiles);
    /// Sorgenti C/C++ e CMakeLists.txt / *.cmake non esclusi.
    [[nodiscard]] bool accepts(const std::filesystem::path& p) const;
    /// Visita i file ammessi. La funzione restituisce false per interrompere.
    void walk(const std::function<bool(const std::filesystem::directory_entry&)>& visit) const;
    [[nodiscard]] const std::filesystem::path& root() const noexcept { return root_; }
private:
    [[nodiscard]] bool dirExcluded(const std::string& relative) const;
    [[nodiscard]] bool fileExcluded(const std::string& relative) const;
    std::filesystem::path root_;
    std::string rootText_;
    std::vector<std::string> dirs_, files_;
};
} // namespace hc
