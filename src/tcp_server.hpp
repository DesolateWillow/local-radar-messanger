#pragma once

#include "win_net.hpp"

#include <atomic>
#include <cstdint>
#include <mutex>
#include <string>

// RAII-сервер приёма входящих TCP-сообщений
class TcpServer {
public:
    TcpServer(std::string my_id, std::string my_nick, std::mutex& cout_mutex);
    ~TcpServer();

    TcpServer(const TcpServer&) = delete;
    TcpServer& operator=(const TcpServer&) = delete;
    TcpServer(TcpServer&&) = delete;
    TcpServer& operator=(TcpServer&&) = delete;

    bool start(std::uint16_t port);
    void run(const std::atomic<bool>& stop);
    void close() noexcept;

private:
    void handleClient(SOCKET client_sock, const std::string& client_ip);

    SOCKET listen_sock_ = INVALID_SOCKET;
    std::string my_id_;
    std::string my_nick_;
    std::mutex& cout_mutex_;
};
