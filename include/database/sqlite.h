#pragma once
/// @file sqlite.h
/// Involucro RAII minimo per SQLite. Un oggetto Connection va usato da un solo thread per volta.
#include <cstdint>
#include <filesystem>
#include <memory>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>

struct sqlite3;
struct sqlite3_stmt;

namespace hc::db {

class Error : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

/// Istruzione preparata. Uso: `auto st = c.prepare("..."); st.bind(1, x); while (st.step()) {...}`
class Statement {
public:
    Statement(sqlite3* db, std::string_view sql);
    Statement& bind(int i, std::int64_t v);
    Statement& bind(int i, int v) { return bind(i, static_cast<std::int64_t>(v)); }
    Statement& bind(int i, bool v) { return bind(i, static_cast<std::int64_t>(v)); }
    Statement& bind(int i, double v);
    Statement& bind(int i, std::string_view v);
    Statement& bind(int i, const char* v) { return bind(i, std::string_view(v)); }
    Statement& bind(int i, const std::string& v) { return bind(i, std::string_view(v)); }
    Statement& bindBlob(int i, std::span<const std::byte> v);
    /// Associa gli argomenti a partire dal parametro 1.
    template <class... A>
    Statement& bindAll(const A&... a) { int i = 0; (bind(++i, a), ...); return *this; }
    /// true se c'è una riga da leggere.
    bool step();
    /// Esegue fino alla fine e riporta l'istruzione allo stato iniziale.
    void run();
    void reset();
    [[nodiscard]] std::int64_t integer(int col) const;
    [[nodiscard]] double real(int col) const;
    [[nodiscard]] std::string text(int col) const;
    [[nodiscard]] std::span<const std::byte> blob(int col) const;
private:
    struct Deleter { void operator()(sqlite3_stmt*) const noexcept; };
    void check(int rc) const;
    sqlite3* db_;
    std::unique_ptr<sqlite3_stmt, Deleter> stmt_;
};

class Connection {
public:
    /// Apre o crea il database e abilita WAL e chiavi esterne. ":memory:" per i test.
    explicit Connection(const std::filesystem::path& file);
    void exec(const std::string& sql);
    [[nodiscard]] Statement prepare(std::string_view sql) { return {db_.get(), sql}; }
    [[nodiscard]] std::int64_t lastInsertId() const;
    [[nodiscard]] int changes() const;
private:
    struct Deleter { void operator()(sqlite3*) const noexcept; };
    std::unique_ptr<sqlite3, Deleter> db_;
};

/// Transazione: rollback automatico se commit() non viene chiamata.
class Transaction {
public:
    explicit Transaction(Connection& c) : c_(c) { c_.exec("BEGIN IMMEDIATE"); }
    ~Transaction();
    Transaction(const Transaction&) = delete;
    Transaction& operator=(const Transaction&) = delete;
    void commit() { c_.exec("COMMIT"); done_ = true; }
private:
    Connection& c_;
    bool done_ = false;
};

/// Versione dello schema prodotta da migrate().
int latestSchemaVersion() noexcept;
/// Porta il database all'ultima versione, una transazione per migrazione.
/// Lancia Error se il file è stato creato da una versione più recente del programma.
void migrate(Connection& c);

} // namespace hc::db
