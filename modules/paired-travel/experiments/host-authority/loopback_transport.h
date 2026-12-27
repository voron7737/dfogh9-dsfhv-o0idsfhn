#pragma once
// Development-only loopback transport. No world mutation and no external listener.
// Production needs authenticated peers, connection lifecycle and nonblocking engine queues.
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#include <cstdint>
#include <vector>
#include <stdexcept>
#include <utility>
#include <limits>
#include <string>

namespace zft::authority::wire {
using Bytes = std::vector<std::uint8_t>;
inline constexpr std::size_t max_payload = 1200;
inline constexpr DWORD io_timeout_ms = 1500;

class Winsock {
public:
    Winsock() {
        WSADATA data{};
        if (WSAStartup(MAKEWORD(2, 2), &data) != 0) throw std::runtime_error("WSAStartup");
    }
    ~Winsock() { WSACleanup(); }
    Winsock(const Winsock&) = delete;
    Winsock& operator=(const Winsock&) = delete;
};

class Socket {
    SOCKET fd_ = INVALID_SOCKET;
public:
    Socket() = default;
    explicit Socket(SOCKET fd) : fd_(fd) {}
    ~Socket() { close(); }
    Socket(const Socket&) = delete;
    Socket& operator=(const Socket&) = delete;
    Socket(Socket&& other) noexcept : fd_(std::exchange(other.fd_, INVALID_SOCKET)) {}
    Socket& operator=(Socket&& other) noexcept {
        if (this != &other) { close(); fd_ = std::exchange(other.fd_, INVALID_SOCKET); }
        return *this;
    }
    bool valid() const noexcept { return fd_ != INVALID_SOCKET; }
    SOCKET get() const noexcept { return fd_; }
    void close() noexcept {
        if (valid()) { closesocket(fd_); fd_ = INVALID_SOCKET; }
    }
};

inline bool set_io_timeout(const Socket& sock) {
    const DWORD ms = io_timeout_ms;
    return setsockopt(sock.get(), SOL_SOCKET, SO_RCVTIMEO,
        reinterpret_cast<const char*>(&ms), sizeof(ms)) == 0
        && setsockopt(sock.get(), SOL_SOCKET, SO_SNDTIMEO,
        reinterpret_cast<const char*>(&ms), sizeof(ms)) == 0;
}

inline Socket tcp_socket() { return Socket(::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP)); }
inline sockaddr_in loopback(std::uint16_t port) {
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    addr.sin_port = htons(port);
    return addr;
}
struct Listener { Socket socket; std::uint16_t port{}; };
inline Listener listen_loopback() {
    Socket sock = tcp_socket();
    if (!sock.valid()) throw std::runtime_error("socket");
    auto addr = loopback(0);
    if (::bind(sock.get(), reinterpret_cast<const sockaddr*>(&addr), sizeof(addr)) != 0
        || ::listen(sock.get(), SOMAXCONN) != 0)
        throw std::runtime_error("loopback listen");
    int n = sizeof(addr);
    if (getsockname(sock.get(), reinterpret_cast<sockaddr*>(&addr), &n) != 0)
        throw std::runtime_error("getsockname");
    return {std::move(sock), ntohs(addr.sin_port)};
}
inline Socket accept_peer(const Listener& listener) {
    fd_set readers;
    FD_ZERO(&readers);
    FD_SET(listener.socket.get(), &readers);
    timeval tv{2, 0};
    if (select(0, &readers, nullptr, nullptr, &tv) != 1) return {};
    sockaddr_in addr{};
    int size = sizeof(addr);
    Socket peer(::accept(listener.socket.get(), reinterpret_cast<sockaddr*>(&addr), &size));
    if (!peer.valid() || addr.sin_addr.s_addr != htonl(INADDR_LOOPBACK) || !set_io_timeout(peer))
        return {};
    return peer;
}
inline Socket connect_loopback(std::uint16_t port) {
    if (port == 0) return {};
    Socket sock = tcp_socket();
    if (!sock.valid() || !set_io_timeout(sock)) return {};
    const auto addr = loopback(port);
    if (::connect(sock.get(), reinterpret_cast<const sockaddr*>(&addr), sizeof(addr)) != 0) return {};
    return sock;
}
inline bool send_exact(Socket& sock, const std::uint8_t* data, std::size_t length) {
    for (std::size_t offset = 0; offset < length;) {
        const int n = ::send(sock.get(), reinterpret_cast<const char*>(data + offset),
            static_cast<int>(length - offset), 0);
        if (n <= 0) { sock.close(); return false; }
        offset += static_cast<std::size_t>(n);
    }
    return true;
}
inline bool recv_exact(Socket& sock, std::uint8_t* data, std::size_t length) {
    for (std::size_t offset = 0; offset < length;) {
        const int n = ::recv(sock.get(), reinterpret_cast<char*>(data + offset),
            static_cast<int>(length - offset), 0);
        if (n <= 0) { sock.close(); return false; }
        offset += static_cast<std::size_t>(n);
    }
    return true;
}
inline bool send_frame(Socket& sock, const Bytes& payload) {
    if (!sock.valid() || payload.empty() || payload.size() > max_payload) return false;
    const auto length = static_cast<std::uint32_t>(payload.size());
    const std::uint8_t h[] = {
        static_cast<std::uint8_t>(length >> 24), static_cast<std::uint8_t>(length >> 16),
        static_cast<std::uint8_t>(length >> 8), static_cast<std::uint8_t>(length)
    };
    return send_exact(sock, h, sizeof h) && send_exact(sock, payload.data(), payload.size());
}
inline bool recv_frame(Socket& sock, Bytes& payload) {
    payload.clear();
    if (!sock.valid()) return false;
    std::uint8_t h[4]{};
    if (!recv_exact(sock, h, sizeof h)) return false;
    const auto length = (std::uint32_t(h[0]) << 24) | (std::uint32_t(h[1]) << 16)
                      | (std::uint32_t(h[2]) << 8) | std::uint32_t(h[3]);
    if (length == 0 || length > max_payload) { sock.close(); return false; }
    Bytes staged(length);
    if (!recv_exact(sock, staged.data(), staged.size())) return false;
    payload = std::move(staged);
    return true;
}
} // namespace zft::authority::wire
