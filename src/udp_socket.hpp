#pragma once

#include "win_net.hpp"

#include <cstddef>
#include <cstdint>
#include <string>

// RAII-обёртка над UDP-сокетом Winsock2
class UdpSocket {
public:
    enum class RecvResult {
        Ok,
        Timeout,
        TooLarge,
        Error
    };

    UdpSocket() = default;
    ~UdpSocket();

    UdpSocket(const UdpSocket&) = delete;
    UdpSocket& operator=(const UdpSocket&) = delete;
    UdpSocket(UdpSocket&&) = delete;
    UdpSocket& operator=(UdpSocket&&) = delete;

    bool openBroadcaster();
    bool openListener(std::uint16_t port, int recv_timeout_ms = 500);
    void close() noexcept;

    bool sendTo(const std::string& ip, std::uint16_t port, const std::string& data) const;
    RecvResult recvFrom(std::string& out_data, std::string& out_ip, std::size_t max_bytes) const;

private:
    SOCKET sock_ = INVALID_SOCKET;
};
