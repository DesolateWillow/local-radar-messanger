#pragma once

#ifndef WIN32_LEAN_AND_MEAN
    #define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
    #define NOMINMAX
#endif

#include <WinSock2.h>
#include <WS2tcpip.h>
#include <Windows.h>

#include <iostream>

#pragma comment(lib, "Ws2_32.lib")

namespace net {

// Включение кодировки UTF-8 в консоли Windows
inline void initConsoleUtf8() noexcept {
    ::SetConsoleCP(CP_UTF8);
    ::SetConsoleOutputCP(CP_UTF8);
}

// RAII-обёртка инициализации и завершения Winsock 2.2
class WsaSession {
public:
    WsaSession() noexcept {
        ::SecureZeroMemory(&ws_data_, sizeof(ws_data_));
        const int res = ::WSAStartup(MAKEWORD(2, 2), &ws_data_);
        if (res != 0) {
            std::cerr << "Ошибка WSAStartup: " << res << '\n';
            return;
        }
        initialized_ = true;
    }

    ~WsaSession() {
        if (initialized_) {
            ::WSACleanup();
        }
    }

    WsaSession(const WsaSession&) = delete;
    WsaSession& operator=(const WsaSession&) = delete;
    WsaSession(WsaSession&&) = delete;
    WsaSession& operator=(WsaSession&&) = delete;

    bool isOk() const noexcept {
        return initialized_;
    }

private:
    WSADATA ws_data_{};
    bool initialized_ = false;
};

} // namespace net
