#include "integration/socket.h"

#include <algorithm>
#include <array>
#include <stdexcept>

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <cerrno>
#include <fcntl.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

namespace hc::integration {
namespace {
#ifdef _WIN32
using Len = int;
SOCKET raw(Socket::Handle h) { return static_cast<SOCKET>(h); }
bool wouldBlock() { return WSAGetLastError() == WSAEWOULDBLOCK; }
void nonBlocking(Socket::Handle h) { u_long on = 1; ioctlsocket(raw(h), FIONBIO, &on); }
void startup() {
    struct Library {
        Library() { WSADATA d; if (WSAStartup(MAKEWORD(2, 2), &d) != 0) throw std::runtime_error("Winsock non disponibile"); }
        ~Library() { WSACleanup(); }
    };
    static const Library library;
}
#else
using Len = socklen_t;
int raw(Socket::Handle h) { return h; }
bool wouldBlock() { return errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR; }
void nonBlocking(Socket::Handle h) { ::fcntl(h, F_SETFL, ::fcntl(h, F_GETFL) | O_NONBLOCK); ::fcntl(h, F_SETFD, FD_CLOEXEC); }
void startup() {}
#endif
sockaddr_in local(int port) {
    sockaddr_in a{};
    a.sin_family = AF_INET;
    a.sin_port = htons(static_cast<std::uint16_t>(port));
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    return a;
}
Socket open() {
    startup();
    Socket s(static_cast<Socket::Handle>(::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP)));
    if (!s.valid()) throw std::runtime_error("socket non disponibile");
    return s;
}
void noDelay(Socket::Handle h) { int on = 1; ::setsockopt(raw(h), IPPROTO_TCP, TCP_NODELAY, reinterpret_cast<const char*>(&on), sizeof on); }
} // namespace

Socket& Socket::operator=(Socket&& o) noexcept { if (this != &o) { close(); h_ = o.h_; o.h_ = kInvalid; } return *this; }
void Socket::close() noexcept {
    if (!valid()) return;
#ifdef _WIN32
    ::closesocket(raw(h_));
#else
    ::close(h_);
#endif
    h_ = kInvalid;
}
Socket Socket::listenLocal(int port) {
    auto s = open();
    int on = 1;
#ifdef _WIN32
    // Impedisce a un altro programma di intercettare la stessa porta.
    ::setsockopt(raw(s.h_), SOL_SOCKET, SO_EXCLUSIVEADDRUSE, reinterpret_cast<const char*>(&on), sizeof on);
#else
    ::setsockopt(s.h_, SOL_SOCKET, SO_REUSEADDR, &on, sizeof on);
#endif
    const auto a = local(port);
    if (::bind(raw(s.h_), reinterpret_cast<const sockaddr*>(&a), sizeof a) != 0 || ::listen(raw(s.h_), 8) != 0)
        throw std::runtime_error("la porta " + std::to_string(port) + " è già in uso");
    nonBlocking(s.h_);
    return s;
}
Socket Socket::connectLocal(int port) {
    auto s = open();
    const auto a = local(port);
    if (::connect(raw(s.h_), reinterpret_cast<const sockaddr*>(&a), sizeof a) != 0) throw std::runtime_error("collegamento non riuscito");
    nonBlocking(s.h_);
    noDelay(s.h_);
    return s;
}
int Socket::port() const {
    sockaddr_in a{};
    Len n = sizeof a;
    return ::getsockname(raw(h_), reinterpret_cast<sockaddr*>(&a), &n) == 0 ? ntohs(a.sin_port) : 0;
}
Socket Socket::accept() const {
    Socket s(static_cast<Handle>(::accept(raw(h_), nullptr, nullptr)));
    if (s.valid()) { nonBlocking(s.h_); noDelay(s.h_); }
    return s;
}
Socket::Io Socket::receive(std::string& out) const {
    std::array<char, 65536> buf;
    for (int i = 0; i < 64; ++i) {  // un client non deve monopolizzare il ciclo
        const auto n = ::recv(raw(h_), buf.data(), static_cast<int>(buf.size()), 0);
        if (n > 0) { out.append(buf.data(), static_cast<std::size_t>(n)); continue; }
        return n < 0 && wouldBlock() ? Io::Ok : Io::Closed;
    }
    return Io::Ok;
}
Socket::Io Socket::send(std::string& data) const {
#ifdef MSG_NOSIGNAL
    constexpr int flags = MSG_NOSIGNAL;
#else
    constexpr int flags = 0;
#endif
    std::size_t sent = 0;
    auto r = Io::Ok;
    while (sent < data.size()) {
        const auto chunk = std::min<std::size_t>(data.size() - sent, 1u << 20);
        const auto n = ::send(raw(h_), data.data() + sent, static_cast<int>(chunk), flags);
        if (n <= 0) { r = wouldBlock() ? Io::WouldBlock : Io::Closed; break; }
        sent += static_cast<std::size_t>(n);
    }
    data.erase(0, sent);
    return r;
}
void poll(std::vector<PollItem>& items, int timeoutMs) {
#ifdef _WIN32
    std::vector<WSAPOLLFD> fds;
    for (const auto& i : items) fds.push_back({raw(i.handle), static_cast<SHORT>(POLLRDNORM | (i.wantWrite ? POLLWRNORM : 0)), 0});
    ::WSAPoll(fds.data(), static_cast<ULONG>(fds.size()), timeoutMs);
#else
    std::vector<pollfd> fds;
    for (const auto& i : items) fds.push_back({i.handle, static_cast<short>(POLLIN | (i.wantWrite ? POLLOUT : 0)), 0});
    ::poll(fds.data(), fds.size(), timeoutMs);
#endif
    for (std::size_t i = 0; i < fds.size(); ++i) {
        items[i].readable = (fds[i].revents & ~POLLOUT) != 0;
        items[i].writable = (fds[i].revents & POLLOUT) != 0;
    }
}
} // namespace hc::integration
