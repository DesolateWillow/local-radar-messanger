#include "tcp_client.hpp"
#include "protocol.hpp"

namespace {

std::string formatWsaError(const char* stage, int err) {
    return std::string(stage) + " (код " + std::to_string(err) + ")";
}

bool connectWithTimeout(SOCKET s, const sockaddr_in& addr, int timeout_ms, std::string& out_reason) {
    u_long non_blocking = 1;
    if (::ioctlsocket(s, FIONBIO, &non_blocking) == SOCKET_ERROR) {
        out_reason = formatWsaError("ioctlsocket(FIONBIO=1)", ::WSAGetLastError());
        return false;
    }

    const int conn_res = ::connect(s, reinterpret_cast<const sockaddr*>(&addr), sizeof(addr));
    if (conn_res == SOCKET_ERROR) {
        const int err = ::WSAGetLastError();
        if (err != WSAEWOULDBLOCK) {
            out_reason = formatWsaError("connect", err);
            return false;
        }

        fd_set write_fds{};
        fd_set except_fds{};
        FD_ZERO(&write_fds);
        FD_ZERO(&except_fds);
        FD_SET(s, &write_fds);
        FD_SET(s, &except_fds);

        timeval tv{};
        tv.tv_sec = timeout_ms / 1000;
        tv.tv_usec = (timeout_ms % 1000) * 1000;

        const int sel = ::select(0, nullptr, &write_fds, &except_fds, &tv);
        if (sel == 0) {
            out_reason = "таймаут подключения (" + std::to_string(timeout_ms) + " мс)";
            return false;
        }
        if (sel == SOCKET_ERROR) {
            out_reason = formatWsaError("select(connect)", ::WSAGetLastError());
            return false;
        }

        int so_err = 0;
        int so_len = sizeof(so_err);
        if (::getsockopt(s, SOL_SOCKET, SO_ERROR, reinterpret_cast<char*>(&so_err), &so_len) == SOCKET_ERROR) {
            out_reason = formatWsaError("getsockopt(SO_ERROR)", ::WSAGetLastError());
            return false;
        }
        if (so_err != 0 || FD_ISSET(s, &except_fds)) {
            out_reason = formatWsaError("ошибка подключения", so_err);
            return false;
        }
    }

    u_long blocking = 0;
    if (::ioctlsocket(s, FIONBIO, &blocking) == SOCKET_ERROR) {
        out_reason = formatWsaError("ioctlsocket(FIONBIO=0)", ::WSAGetLastError());
        return false;
    }
    return true;
}

bool sendAll(SOCKET s, const std::string& data, std::string& out_reason) {
    std::size_t total_sent = 0;
    while (total_sent < data.size()) {
        const int sent = ::send(
            s,
            data.data() + total_sent,
            static_cast<int>(data.size() - total_sent),
            0);
        if (sent == SOCKET_ERROR) {
            out_reason = formatWsaError("send", ::WSAGetLastError());
            return false;
        }
        if (sent == 0) {
            out_reason = "соединение закрыто при отправке";
            return false;
        }
        total_sent += static_cast<std::size_t>(sent);
    }
    return true;
}

bool recvAckLine(SOCKET s, std::size_t max_bytes, std::string& out_line, std::string& out_reason) {
    out_line.clear();
    char ch = '\0';

    while (out_line.size() < max_bytes) {
        const int received = ::recv(s, &ch, 1, 0);
        if (received == SOCKET_ERROR) {
            const int err = ::WSAGetLastError();
            out_reason = (err == WSAETIMEDOUT)
                ? "таймаут ожидания ACK"
                : formatWsaError("recv(ACK)", err);
            return false;
        }
        if (received == 0) {
            out_reason = "получатель закрыл соединение без ACK";
            return false;
        }
        out_line.push_back(ch);
        if (ch == '\n') {
            return true;
        }
    }

    out_reason = "ответ получателя превысил 1024 байта";
    return false;
}

} // namespace

TcpClient::~TcpClient() {
    close();
}

void TcpClient::close() noexcept {
    if (sock_ != INVALID_SOCKET) {
        ::closesocket(sock_);
        sock_ = INVALID_SOCKET;
    }
}

SendResult TcpClient::sendMessage(const std::string& ip,
                                   std::uint16_t port,
                                   const std::string& packet_data,
                                   int timeout_ms) {
    close();

    sock_ = ::socket(AF_INET, SOCK_STREAM, 0);
    if (sock_ == INVALID_SOCKET) {
        return {false, formatWsaError("socket", ::WSAGetLastError())};
    }

    sockaddr_in addr{};
    ::SecureZeroMemory(&addr, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_port = ::htons(port);
    if (::inet_pton(AF_INET, ip.c_str(), &addr.sin_addr) != 1) {
        close();
        return {false, "некорректный IP получателя: " + ip};
    }

    std::string reason;
    if (!connectWithTimeout(sock_, addr, timeout_ms, reason)) {
        close();
        return {false, reason};
    }

    const DWORD io_timeout = static_cast<DWORD>(timeout_ms);
    ::setsockopt(sock_, SOL_SOCKET, SO_RCVTIMEO,
                 reinterpret_cast<const char*>(&io_timeout), sizeof(io_timeout));
    ::setsockopt(sock_, SOL_SOCKET, SO_SNDTIMEO,
                 reinterpret_cast<const char*>(&io_timeout), sizeof(io_timeout));

    if (!sendAll(sock_, packet_data, reason)) {
        close();
        return {false, reason};
    }

    std::string reply;
    if (!recvAckLine(sock_, ittop::max_packet_bytes, reply, reason)) {
        close();
        return {false, reason};
    }

    close();

    const auto parsed = ittop::parsePacket(reply, ittop::Transport::Tcp);
    if (!parsed.has_value() || parsed->type != ittop::PacketType::Ack) {
        return {false, "некорректный ответ ACK от получателя"};
    }

    return {true, ""};
}
