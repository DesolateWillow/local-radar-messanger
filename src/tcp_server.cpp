#include "tcp_server.hpp"
#include "protocol.hpp"

#include <iostream>
#include <utility>

namespace {

// Локальная RAII-обёртка для клиентского сокета
class ClientSocketGuard {
public:
    explicit ClientSocketGuard(SOCKET s) noexcept : sock_(s) {}
    ~ClientSocketGuard() {
        if (sock_ != INVALID_SOCKET) {
            ::closesocket(sock_);
        }
    }

    ClientSocketGuard(const ClientSocketGuard&) = delete;
    ClientSocketGuard& operator=(const ClientSocketGuard&) = delete;

    SOCKET get() const noexcept {
        return sock_;
    }

private:
    SOCKET sock_;
};

bool sendAll(SOCKET s, const std::string& data) noexcept {
    std::size_t total_sent = 0;
    while (total_sent < data.size()) {
        const int chunk = ::send(
            s,
            data.data() + total_sent,
            static_cast<int>(data.size() - total_sent),
            0);
        if (chunk <= 0) {
            return false;
        }
        total_sent += static_cast<std::size_t>(chunk);
    }
    return true;
}

bool readLineWithLimit(SOCKET s, std::size_t max_bytes, std::string& out_line) noexcept {
    out_line.clear();
    char ch = '\0';

    while (out_line.size() < max_bytes) {
        const int received = ::recv(s, &ch, 1, 0);
        if (received <= 0) {
            return false;
        }
        out_line.push_back(ch);
        if (ch == '\n') {
            return true;
        }
    }

    // Лимит достигнут без завершающего '\n' — отбрасываем поток
    return false;
}

} // namespace

TcpServer::TcpServer(std::string my_id, std::string my_nick, std::mutex& cout_mutex)
    : my_id_(std::move(my_id)),
      my_nick_(std::move(my_nick)),
      cout_mutex_(cout_mutex) {}

TcpServer::~TcpServer() {
    close();
}

void TcpServer::close() noexcept {
    if (listen_sock_ != INVALID_SOCKET) {
        ::closesocket(listen_sock_);
        listen_sock_ = INVALID_SOCKET;
    }
}

bool TcpServer::start(std::uint16_t port) {
    close();

    listen_sock_ = ::socket(AF_INET, SOCK_STREAM, 0);
    if (listen_sock_ == INVALID_SOCKET) {
        std::cerr << "Ошибка socket(TCP server): " << ::WSAGetLastError() << '\n';
        return false;
    }

    const BOOL reuse_addr = TRUE;
    if (::setsockopt(listen_sock_, SOL_SOCKET, SO_REUSEADDR,
                     reinterpret_cast<const char*>(&reuse_addr),
                     sizeof(reuse_addr)) == SOCKET_ERROR) {
        std::cerr << "Ошибка setsockopt(SO_REUSEADDR TCP): " << ::WSAGetLastError() << '\n';
        close();
        return false;
    }

    sockaddr_in addr{};
    ::SecureZeroMemory(&addr, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = ::htonl(INADDR_ANY);
    addr.sin_port = ::htons(port);

    if (::bind(listen_sock_, reinterpret_cast<const sockaddr*>(&addr), sizeof(addr)) == SOCKET_ERROR) {
        std::cerr << "Ошибка bind(TCP " << port << "): " << ::WSAGetLastError() << '\n';
        close();
        return false;
    }

    if (::listen(listen_sock_, SOMAXCONN) == SOCKET_ERROR) {
        std::cerr << "Ошибка listen(TCP): " << ::WSAGetLastError() << '\n';
        close();
        return false;
    }

    return true;
}

void TcpServer::run(const std::atomic<bool>& stop) {
    if (listen_sock_ == INVALID_SOCKET) {
        return;
    }

    while (!stop.load()) {
        fd_set read_fds{};
        FD_ZERO(&read_fds);
        FD_SET(listen_sock_, &read_fds);

        timeval tv{};
        tv.tv_sec = 0;
        tv.tv_usec = 500000;

        const int ready = ::select(0, &read_fds, nullptr, nullptr, &tv);
        if (ready == SOCKET_ERROR) {
            if (!stop.load()) {
                std::lock_guard<std::mutex> lock(cout_mutex_);
                std::cerr << "Ошибка select(TCP server): " << ::WSAGetLastError() << '\n';
            }
            break;
        }
        if (ready == 0 || !FD_ISSET(listen_sock_, &read_fds)) {
            continue;
        }

        sockaddr_in client_addr{};
        ::SecureZeroMemory(&client_addr, sizeof(client_addr));
        int addr_len = sizeof(client_addr);

        SOCKET client_sock = ::accept(
            listen_sock_,
            reinterpret_cast<sockaddr*>(&client_addr),
            &addr_len);
        if (client_sock == INVALID_SOCKET) {
            continue;
        }

        char ip_buf[INET_ADDRSTRLEN]{};
        ::SecureZeroMemory(ip_buf, sizeof(ip_buf));
        if (::inet_ntop(AF_INET, &client_addr.sin_addr, ip_buf, sizeof(ip_buf)) == nullptr) {
            ::closesocket(client_sock);
            continue;
        }

        handleClient(client_sock, std::string(ip_buf));
    }
}

void TcpServer::handleClient(SOCKET client_sock, const std::string& client_ip) {
    ClientSocketGuard guard(client_sock);

    const DWORD io_timeout_ms = 3000;
    ::setsockopt(guard.get(), SOL_SOCKET, SO_RCVTIMEO,
                 reinterpret_cast<const char*>(&io_timeout_ms), sizeof(io_timeout_ms));
    ::setsockopt(guard.get(), SOL_SOCKET, SO_SNDTIMEO,
                 reinterpret_cast<const char*>(&io_timeout_ms), sizeof(io_timeout_ms));

    std::string raw_line;
    if (!readLineWithLimit(guard.get(), ittop::max_packet_bytes, raw_line)) {
        return;
    }

    const auto packet = ittop::parsePacket(raw_line, ittop::Transport::Tcp);
    if (!packet.has_value() || packet->type != ittop::PacketType::Msg) {
        return;
    }

    {
        std::lock_guard<std::mutex> lock(cout_mutex_);
        std::cout << "\n[MSG] " << packet->nickname
                  << " (" << packet->sender_id << " / " << client_ip << "): "
                  << packet->payload << '\n';
    }

    const auto ack = ittop::buildAck(my_id_, my_nick_);
    if (ack.has_value()) {
        sendAll(guard.get(), *ack);
    }
}
