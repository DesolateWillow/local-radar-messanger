#include "udp_socket.hpp"

#include <iostream>
#include <vector>

UdpSocket::~UdpSocket() {
    close();
}

void UdpSocket::close() noexcept {
    if (sock_ != INVALID_SOCKET) {
        ::closesocket(sock_);
        sock_ = INVALID_SOCKET;
    }
}

bool UdpSocket::openBroadcaster() {
    close();

    sock_ = ::socket(AF_INET, SOCK_DGRAM, 0);
    if (sock_ == INVALID_SOCKET) {
        std::cerr << "Ошибка socket(UDP broadcaster): " << ::WSAGetLastError() << '\n';
        return false;
    }

    const BOOL broadcast_enable = TRUE;
    if (::setsockopt(sock_, SOL_SOCKET, SO_BROADCAST,
                     reinterpret_cast<const char*>(&broadcast_enable),
                     sizeof(broadcast_enable)) == SOCKET_ERROR) {
        std::cerr << "Ошибка setsockopt(SO_BROADCAST): " << ::WSAGetLastError() << '\n';
        close();
        return false;
    }

    return true;
}

bool UdpSocket::openListener(std::uint16_t port, int recv_timeout_ms) {
    close();

    sock_ = ::socket(AF_INET, SOCK_DGRAM, 0);
    if (sock_ == INVALID_SOCKET) {
        std::cerr << "Ошибка socket(UDP listener): " << ::WSAGetLastError() << '\n';
        return false;
    }

    const BOOL reuse_addr = TRUE;
    if (::setsockopt(sock_, SOL_SOCKET, SO_REUSEADDR,
                     reinterpret_cast<const char*>(&reuse_addr),
                     sizeof(reuse_addr)) == SOCKET_ERROR) {
        std::cerr << "Ошибка setsockopt(SO_REUSEADDR): " << ::WSAGetLastError() << '\n';
        close();
        return false;
    }

    const DWORD timeout = static_cast<DWORD>(recv_timeout_ms);
    if (::setsockopt(sock_, SOL_SOCKET, SO_RCVTIMEO,
                     reinterpret_cast<const char*>(&timeout),
                     sizeof(timeout)) == SOCKET_ERROR) {
        std::cerr << "Ошибка setsockopt(SO_RCVTIMEO): " << ::WSAGetLastError() << '\n';
        close();
        return false;
    }

    sockaddr_in addr{};
    ::SecureZeroMemory(&addr, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = ::htonl(INADDR_ANY);
    addr.sin_port = ::htons(port);

    if (::bind(sock_, reinterpret_cast<const sockaddr*>(&addr), sizeof(addr)) == SOCKET_ERROR) {
        std::cerr << "Ошибка bind(UDP " << port << "): " << ::WSAGetLastError() << '\n';
        close();
        return false;
    }

    return true;
}

bool UdpSocket::sendTo(const std::string& ip, std::uint16_t port, const std::string& data) const {
    if (sock_ == INVALID_SOCKET) {
        return false;
    }

    sockaddr_in addr{};
    ::SecureZeroMemory(&addr, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_port = ::htons(port);
    if (::inet_pton(AF_INET, ip.c_str(), &addr.sin_addr) != 1) {
        std::cerr << "Некорректный IP для UDP sendto: " << ip << '\n';
        return false;
    }

    const int sent = ::sendto(sock_, data.data(), static_cast<int>(data.size()), 0,
                              reinterpret_cast<const sockaddr*>(&addr), sizeof(addr));
    if (sent == SOCKET_ERROR) {
        std::cerr << "Ошибка sendto: " << ::WSAGetLastError() << '\n';
        return false;
    }

    return true;
}

UdpSocket::RecvResult UdpSocket::recvFrom(std::string& out_data,
                                           std::string& out_ip,
                                           std::size_t max_bytes) const {
    out_data.clear();
    out_ip.clear();

    if (sock_ == INVALID_SOCKET) {
        return RecvResult::Error;
    }

    std::vector<char> buffer(max_bytes + 1);
    sockaddr_in from_addr{};
    ::SecureZeroMemory(&from_addr, sizeof(from_addr));
    int from_len = sizeof(from_addr);

    const int received = ::recvfrom(sock_, buffer.data(), static_cast<int>(buffer.size()), 0,
                                    reinterpret_cast<sockaddr*>(&from_addr), &from_len);
    if (received == SOCKET_ERROR) {
        const int err = ::WSAGetLastError();
        if (err == WSAETIMEDOUT) {
            return RecvResult::Timeout;
        }
        if (err == WSAEMSGSIZE) {
            return RecvResult::TooLarge;
        }
        std::cerr << "Ошибка recvfrom: " << err << '\n';
        return RecvResult::Error;
    }

    if (static_cast<std::size_t>(received) > max_bytes) {
        return RecvResult::TooLarge;
    }

    char ip_buf[INET_ADDRSTRLEN]{};
    ::SecureZeroMemory(ip_buf, sizeof(ip_buf));
    if (::inet_ntop(AF_INET, &from_addr.sin_addr, ip_buf, sizeof(ip_buf)) == nullptr) {
        return RecvResult::Error;
    }

    out_data.assign(buffer.data(), static_cast<std::size_t>(received));
    out_ip = ip_buf;
    return RecvResult::Ok;
}
