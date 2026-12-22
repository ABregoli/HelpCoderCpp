#include "database/sqlite.h"

#include <sqlite3.h>

#include "utils/file_util.h"

namespace hc::db {

void Statement::Deleter::operator()(sqlite3_stmt* s) const noexcept { sqlite3_finalize(s); }
void Connection::Deleter::operator()(sqlite3* d) const noexcept { sqlite3_close_v2(d); }

Statement::Statement(sqlite3* db, std::string_view sql) : db_(db) {
    sqlite3_stmt* s = nullptr;
    check(sqlite3_prepare_v2(db, sql.data(), static_cast<int>(sql.size()), &s, nullptr));
    stmt_.reset(s);
}
void Statement::check(int rc) const {
    if (rc != SQLITE_OK) throw Error(std::string("SQLite: ") + sqlite3_errmsg(db_));
}
Statement& Statement::bind(int i, std::int64_t v) { check(sqlite3_bind_int64(stmt_.get(), i, v)); return *this; }
Statement& Statement::bind(int i, double v) { check(sqlite3_bind_double(stmt_.get(), i, v)); return *this; }
Statement& Statement::bind(int i, std::string_view v) {
    check(sqlite3_bind_text64(stmt_.get(), i, v.data() ? v.data() : "", v.size(), SQLITE_TRANSIENT, SQLITE_UTF8));
    return *this;
}
Statement& Statement::bindBlob(int i, std::span<const std::byte> v) {
    check(sqlite3_bind_blob64(stmt_.get(), i, v.data(), v.size(), SQLITE_TRANSIENT));
    return *this;
}
bool Statement::step() {
    const int rc = sqlite3_step(stmt_.get());
    if (rc == SQLITE_ROW) return true;
    if (rc == SQLITE_DONE) return false;
    throw Error(std::string("SQLite: ") + sqlite3_errmsg(db_));
}
void Statement::run() { while (step()) {} reset(); }
void Statement::reset() { sqlite3_reset(stmt_.get()); }
std::int64_t Statement::integer(int c) const { return sqlite3_column_int64(stmt_.get(), c); }
double Statement::real(int c) const { return sqlite3_column_double(stmt_.get(), c); }
std::string Statement::text(int c) const {
    const auto* p = reinterpret_cast<const char*>(sqlite3_column_text(stmt_.get(), c));
    return p ? std::string(p, static_cast<std::size_t>(sqlite3_column_bytes(stmt_.get(), c))) : std::string{};
}
std::span<const std::byte> Statement::blob(int c) const {
    const auto* p = static_cast<const std::byte*>(sqlite3_column_blob(stmt_.get(), c));
    return {p, p ? static_cast<std::size_t>(sqlite3_column_bytes(stmt_.get(), c)) : 0};
}

Connection::Connection(const std::filesystem::path& file) {
    if (file != ":memory:" && file.has_parent_path()) std::filesystem::create_directories(file.parent_path());
    sqlite3* d = nullptr;
    const int rc = sqlite3_open_v2(util::fromPath(file).c_str(), &d, SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE, nullptr);
    db_.reset(d);
    if (rc != SQLITE_OK) throw Error(std::string("apertura database: ") + (d ? sqlite3_errmsg(d) : "memoria esaurita"));
    sqlite3_busy_timeout(d, 5000);
    exec("PRAGMA journal_mode=WAL; PRAGMA synchronous=NORMAL; PRAGMA foreign_keys=ON; PRAGMA secure_delete=ON;");
}
void Connection::exec(const std::string& sql) {
    char* msg = nullptr;
    if (sqlite3_exec(db_.get(), sql.c_str(), nullptr, nullptr, &msg) != SQLITE_OK) {
        const std::string m = msg ? msg : "errore sconosciuto";
        sqlite3_free(msg);
        throw Error("SQLite: " + m);
    }
}
std::int64_t Connection::lastInsertId() const { return sqlite3_last_insert_rowid(db_.get()); }
int Connection::changes() const { return sqlite3_changes(db_.get()); }

Transaction::~Transaction() {
    if (done_) return;
    try { c_.exec("ROLLBACK"); } catch (const Error&) { /* già annullata da SQLite */ }
}
} // namespace hc::db
