#include "protocol.hpp"
#include "win_net.hpp"

#include <iostream>
#include <string>

int main(int argc, char* argv[]) {
    net::initConsoleUtf8();
    net::WsaSession wsa;
    if (!wsa.isOk()) {
        return 1;
    }

    const std::string broadcast_ip =
        (argc >= 2 && argv[1] != nullptr && argv[1][0] != '\0')
            ? argv[1]
            : std::string(ittop::default_broadcast);

    const auto hello = ittop::buildHello(ittop::default_sender_id, ittop::default_nickname);
    if (!hello.has_value()) {
        std::cerr << "Ошибка параметров протокола\n";
        return 1;
    }

    std::cout << "ITTOP chat (Windows / Winsock2)\n";
    std::cout << "SENDER_ID: " << ittop::default_sender_id
              << ", NICKNAME: " << ittop::default_nickname
              << ", BROADCAST: " << broadcast_ip << '\n';
    return 0;
}
