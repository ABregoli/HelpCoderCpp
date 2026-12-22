#include "patch/diff.h"

#include <algorithm>

namespace hc::patch {
namespace {
std::vector<std::string_view> linesWithEol(std::string_view t) {
    std::vector<std::string_view> out;
    while (!t.empty()) {
        const auto nl = t.find('\n');
        const auto n = nl == std::string_view::npos ? t.size() : nl + 1;
        out.push_back(t.substr(0, n));
        t.remove_prefix(n);
    }
    return out;
}
} // namespace

Diff diffLines(std::string_view before, std::string_view after) {
    const auto a = linesWithEol(before), b = linesWithEol(after);
    std::size_t pre = 0;
    while (pre < a.size() && pre < b.size() && a[pre] == b[pre]) ++pre;
    std::size_t suf = 0;
    while (suf < a.size() - pre && suf < b.size() - pre && a[a.size() - 1 - suf] == b[b.size() - 1 - suf]) ++suf;
    const int n = static_cast<int>(a.size() - pre - suf), m = static_cast<int>(b.size() - pre - suf);

    // Myers sulla parte centrale, conservando la frontiera di ogni passo per ricostruire il percorso.
    // Oltre il limite si ripiega su "tutto sostituito": è corretto, solo meno compatto.
    constexpr int kMaxEdits = 2000;
    std::vector<LineOp> ops;
    const int limit = std::min(n + m, kMaxEdits);
    std::vector<std::vector<int>> trace;
    std::vector<int> v(static_cast<std::size_t>(2 * limit + 3), 0);
    const auto at = [&](std::vector<int>& x, int k) -> int& { return x[static_cast<std::size_t>(k + limit + 1)]; };
    bool found = n + m == 0;
    int steps = 0;
    for (int d = 0; d <= limit && !found; ++d) {
        trace.push_back(v);
        for (int k = -d; k <= d; k += 2) {
            int x = (k == -d || (k != d && at(v, k - 1) < at(v, k + 1))) ? at(v, k + 1) : at(v, k - 1) + 1;
            int y = x - k;
            while (x < n && y < m && a[pre + static_cast<std::size_t>(x)] == b[pre + static_cast<std::size_t>(y)]) { ++x; ++y; }
            at(v, k) = x;
            if (x >= n && y >= m) { found = true; steps = d; break; }
        }
    }
    if (n + m > 0) {
        if (found) {
            int x = n, y = m;
            for (int d = steps; d >= 0; --d) {
                auto& pv = trace[static_cast<std::size_t>(d)];
                const int k = x - y;
                if (d == 0) { while (x > 0 && y > 0) { ops.push_back(LineOp::Equal); --x; --y; } break; }
                const bool down = k == -d || (k != d && at(pv, k - 1) < at(pv, k + 1));
                const int pk = down ? k + 1 : k - 1;
                const int px = at(pv, pk), py = px - pk;
                // Diagonale percorsa dopo la mossa: si ferma al punto (px, py+1) oppure (px+1, py).
                const int sx = down ? px : px + 1;
                while (x > sx) { ops.push_back(LineOp::Equal); --x; --y; }
                ops.push_back(down ? LineOp::Added : LineOp::Removed);
                x = px; y = py;
            }
            std::reverse(ops.begin(), ops.end());
        } else {
            ops.insert(ops.end(), static_cast<std::size_t>(n), LineOp::Removed);
            ops.insert(ops.end(), static_cast<std::size_t>(m), LineOp::Added);
        }
    }

    Diff out;
    std::size_t i = 0, j = 0;
    bool inHunk = false;
    const auto equal = [&] {
        out.lines.push_back({LineOp::Equal, static_cast<int>(i + 1), static_cast<int>(j + 1), std::string(a[i]), -1});
        ++i; ++j; inHunk = false;
    };
    const auto change = [&](LineOp op) {
        if (!inHunk) { ++out.hunkCount; inHunk = true; }
        const bool rem = op == LineOp::Removed;
        out.lines.push_back({op, rem ? static_cast<int>(i + 1) : 0, rem ? 0 : static_cast<int>(j + 1), std::string(rem ? a[i] : b[j]), out.hunkCount - 1});
        rem ? ++i : ++j;
    };
    for (std::size_t k = 0; k < pre; ++k) equal();
    for (const auto op : ops) op == LineOp::Equal ? equal() : change(op);
    for (std::size_t k = 0; k < suf; ++k) equal();
    return out;
}

std::vector<SideRow> Diff::sideBySide() const {
    std::vector<SideRow> rows;
    for (std::size_t i = 0; i < lines.size();) {
        if (lines[i].op == LineOp::Equal) { rows.push_back({static_cast<int>(i), static_cast<int>(i), false}); ++i; continue; }
        std::vector<int> rem, add;
        const int h = lines[i].hunk;
        for (; i < lines.size() && lines[i].hunk == h; ++i) (lines[i].op == LineOp::Removed ? rem : add).push_back(static_cast<int>(i));
        for (std::size_t k = 0; k < std::max(rem.size(), add.size()); ++k)
            rows.push_back({k < rem.size() ? rem[k] : -1, k < add.size() ? add[k] : -1, k < rem.size() && k < add.size()});
    }
    return rows;
}

std::string Diff::apply(const std::vector<std::size_t>& hunks) const {
    std::string out;
    for (const auto& l : lines) {
        const bool chosen = l.hunk >= 0 && std::find(hunks.begin(), hunks.end(), static_cast<std::size_t>(l.hunk)) != hunks.end();
        if (l.op == LineOp::Equal || (l.op == LineOp::Added) == chosen) out += l.text;
    }
    return out;
}

std::string unifiedDiff(const Diff& d, const std::string& path) {
    constexpr int kContext = 3;
    std::string out = "--- a/" + path + "\n+++ b/" + path + "\n";
    const int size = static_cast<int>(d.lines.size());
    const auto changed = [&](int i) { return d.lines[static_cast<std::size_t>(i)].op != LineOp::Equal; };
    for (int i = 0; i < size;) {
        if (!changed(i)) { ++i; continue; }
        const int begin = std::max(0, i - kContext);
        int end = i, gap = 0;
        for (int k = i; k < size && gap <= 2 * kContext; ++k) { if (changed(k)) { end = k; gap = 0; } else ++gap; }
        const int stop = std::min(size, end + 1 + kContext);
        int o = 0, n = 0, oStart = 0, nStart = 0;
        for (int k = 0; k < stop; ++k) {
            const auto op = d.lines[static_cast<std::size_t>(k)].op;
            if (k < begin) { oStart += op != LineOp::Added; nStart += op != LineOp::Removed; }
            else { o += op != LineOp::Added; n += op != LineOp::Removed; }
        }
        out += "@@ -" + std::to_string(oStart + (o ? 1 : 0)) + "," + std::to_string(o) + " +" + std::to_string(nStart + (n ? 1 : 0)) + "," + std::to_string(n) + " @@\n";
        for (int k = begin; k < stop; ++k) {
            const auto& l = d.lines[static_cast<std::size_t>(k)];
            out += l.op == LineOp::Equal ? ' ' : l.op == LineOp::Added ? '+' : '-';
            out += l.text;
            if (l.text.empty() || l.text.back() != '\n') out += "\n\\ No newline at end of file\n";
        }
        i = stop;
    }
    return out;
}
} // namespace hc::patch
