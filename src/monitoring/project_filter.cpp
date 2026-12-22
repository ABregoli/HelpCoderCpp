#include "monitoring/project_filter.h"

#include "utils/file_util.h"
#include "utils/string_util.h"

namespace hc {
namespace fs = std::filesystem;
namespace {
bool relevant(const fs::path& p) { return util::isCppFile(p) || p.filename() == "CMakeLists.txt" || p.extension() == ".cmake"; }
} // namespace

ProjectFilter::ProjectFilter(fs::path root, std::vector<std::string> dirs, std::vector<std::string> files)
    : root_(util::toPath(util::normalizePath(root))), rootText_(util::fromPath(root_)), dirs_(std::move(dirs)), files_(std::move(files)) {
    if (!rootText_.ends_with('/')) rootText_ += '/';
}
bool ProjectFilter::dirExcluded(const std::string& rel) const {
    const auto name = rel.substr(rel.rfind('/') + 1);
    for (const auto& d : dirs_) if (util::globMatch(d, d.find('/') == std::string::npos ? name : rel)) return true;
    return false;
}
bool ProjectFilter::fileExcluded(const std::string& rel) const {
    const auto name = rel.substr(rel.rfind('/') + 1);
    for (const auto& f : files_) if (util::globMatch(f, f.find('/') == std::string::npos ? name : rel)) return true;
    return false;
}
bool ProjectFilter::accepts(const fs::path& p) const {
    if (root_.empty() || !relevant(p) || !util::isInside(root_, p)) return false;
    const auto full = util::normalizePath(p);
    if (full.size() <= rootText_.size()) return false;
    const auto rel = full.substr(rootText_.size());
    for (auto s = rel.find('/'); s != std::string::npos; s = rel.find('/', s + 1))
        if (dirExcluded(rel.substr(0, s))) return false;
    return !fileExcluded(rel);
}
void ProjectFilter::walk(const std::function<bool(const fs::directory_entry&)>& visit) const {
    std::error_code ec;
    // I link simbolici a directory non vengono seguiti: potrebbero uscire dal progetto o formare cicli.
    for (fs::recursive_directory_iterator it(root_, fs::directory_options::skip_permission_denied, ec), end; !ec && it != end; it.increment(ec)) {
        std::error_code e2;
        const auto text = util::fromPath(it->path());
        if (text.size() <= rootText_.size()) continue;
        const auto rel = text.substr(rootText_.size());
        if (it->is_directory(e2)) { if (dirExcluded(rel)) it.disable_recursion_pending(); continue; }
        if (!it->is_regular_file(e2) || !relevant(it->path()) || fileExcluded(rel)) continue;
        if (it->is_symlink(e2) && !util::isInside(root_, it->path())) continue;
        if (!visit(*it)) return;
    }
}
} // namespace hc
