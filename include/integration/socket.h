#pragma once
/// @file socket.h
/// Socket TCP minimi, limitati a 127.0.0.1.
#include <cstdint>
#include <string>
#include <vector>

namespace hc::integration {
/// Socket non bloccante con chiusura automatica.
class Socket {
public:
#ifdef _WIN32
    using Handle = std::uintptr_t;
#else
    using Handle = int;
#endif
    static constexpr Handle kInvalid = static_cast<Handle>(-1);
    Socket() = default;
    explicit Socket(Handle h) : h_(h) {}
    Socket(Socket&& o) noexcept : h_(o.h_) { o.h_ = kInvalid; }
    Socket& operator=(Socket&& o) noexcept;
    ~Socket() { close(); }
    void close() noexcept;
    [[nodiscard]] bool valid() const noexcept { return h_ != kInvalid; }
    [[nodiscard]] Handle handle() const noexcept { return h_; }

    /// Ascolta su 127.0.0.1. Porta 0 = scelta dal sistema. Lancia std::runtime_error.
    static Socket listenLocal(int port);
    static Socket connectLocal(int port);
    [[nodiscard]] int port() const;
    [[nodiscard]] Socket accept() const;
    enum class Io { Ok, WouldBlock, Closed };
    /// Aggiunge a out i byte disponibili.
    Io receive(std::string& out) const;
    /// Invia quanto possibile e lo toglie da data.
    Io send(std::string& data) const;
private:
    Handle h_ = kInvalid;
};
struct PollItem { Socket::Handle handle; bool wantWrite = false; bool readable = false, writable = false; };
/// Attende un evento su uno dei socket.
void poll(std::vector<PollItem>& items, int timeoutMs);
} // namespace hc::integration
