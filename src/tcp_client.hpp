#pragma once

#include "win_net.hpp"

#include <cstdint>
#include <string>

// Результат доставки личного TCP-сообщения
struct SendResult {
    bool delivered = false;
    std::string reason;
};

// RAII-клиент для отправки TCP-сообщения и ожидания ACK
class TcpClient {
public:
    TcpClient() = default;
    ~TcpClient();

    TcpClient(const TcpClient&) = delete;
    TcpClient& operator=(const TcpClient&) = delete;
    TcpClient(TcpClient&&) = delete;
    TcpClient& operator=(TcpClient&&) = delete;

    SendResult sendMessage(const std::string& ip,
                            std::uint16_t port,
                            const std::string& packet_data,
                            int timeout_ms = 3000);
    void close() noexcept;

private:
    SOCKET sock_ = INVALID_SOCKET;
};
