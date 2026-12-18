#include "peer_manager.hpp"
#include "protocol.hpp"
#include "tcp_client.hpp"
#include "tcp_server.hpp"
#include "udp_socket.hpp"
#include "win_net.hpp"

#include <atomic>
#include <chrono>
#include <iostream>
#include <mutex>
#include <string>
#include <string_view>
#include <thread>

namespace {

void sleepInterruptible(const std::atomic<bool>& stop, std::chrono::milliseconds total) {
    constexpr auto step = std::chrono::milliseconds(100);
    auto elapsed = std::chrono::milliseconds(0);
    while (!stop.load() && elapsed < total) {
        std::this_thread::sleep_for(step);
        elapsed += step;
    }
}

void runUdpBroadcaster(const UdpSocket& sock,
                         const std::string& broadcast_ip,
                         const std::string& my_id,
                         const std::string& my_nick,
                         const std::atomic<bool>& stop) {
    const auto hello = ittop::buildHello(my_id, my_nick);
    const auto bye = ittop::buildBye(my_id, my_nick);
    if (!hello.has_value() || !bye.has_value()) {
        return;
    }

    while (!stop.load()) {
        sock.sendTo(broadcast_ip, ittop::default_port, *hello);
        sleepInterruptible(stop, std::chrono::seconds(3));
    }

    // Две отправки BYE для надёжности поверх UDP
    sock.sendTo(broadcast_ip, ittop::default_port, *bye);
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    sock.sendTo(broadcast_ip, ittop::default_port, *bye);
}

void runUdpListener(const UdpSocket& sock,
                      PeerManager& peers,
                      const std::string& my_id,
                      const std::atomic<bool>& stop) {
    std::string raw;
    std::string sender_ip;

    while (!stop.load()) {
        const auto res = sock.recvFrom(raw, sender_ip, ittop::max_packet_bytes);
        if (res == UdpSocket::RecvResult::Ok) {
            const auto pkt = ittop::parsePacket(raw, ittop::Transport::Udp);
            if (pkt.has_value() && pkt->sender_id != my_id) {
                if (pkt->type == ittop::PacketType::Hello) {
                    peers.upsert(pkt->sender_id, pkt->nickname, sender_ip);
                } else if (pkt->type == ittop::PacketType::Bye) {
                    peers.remove(pkt->sender_id);
                }
            }
        }
        peers.removeExpired(std::chrono::seconds(10));
    }
}

void printPeers(const PeerManager& peers, std::mutex& cout_mutex) {
    const auto list = peers.listPeers();
    const auto now = std::chrono::steady_clock::now();

    std::lock_guard<std::mutex> lock(cout_mutex);
    if (list.empty()) {
        std::cout << "Активных пользователей нет.\n";
        return;
    }

    std::cout << "Активные пользователи (" << list.size() << "):\n";
    for (const auto& [id, info] : list) {
        const auto age = std::chrono::duration_cast<std::chrono::seconds>(now - info.last_seen).count();
        std::cout << "  " << id << " | " << info.nickname
                  << " | " << info.ip << " | " << age << " с назад\n";
    }
}

void handleMsgCommand(std::string_view args,
                        const PeerManager& peers,
                        const std::string& my_id,
                        const std::string& my_nick,
                        std::mutex& cout_mutex) {
    while (!args.empty() && args.front() == ' ') {
        args.remove_prefix(1);
    }

    const std::size_t space_pos = args.find(' ');
    if (space_pos == std::string_view::npos) {
        std::lock_guard<std::mutex> lock(cout_mutex);
        std::cout << "Использование: /msg <SENDER_ID> <текст>\n";
        return;
    }

    const std::string_view target_id_sv = args.substr(0, space_pos);
    std::string_view text_sv = args.substr(space_pos + 1);
    while (!text_sv.empty() && text_sv.front() == ' ') {
        text_sv.remove_prefix(1);
    }

    if (!ittop::isValidSenderId(target_id_sv)) {
        std::lock_guard<std::mutex> lock(cout_mutex);
        std::cout << "Некорректный SENDER_ID получателя.\n";
        return;
    }
    if (!ittop::isValidMsgPayload(text_sv)) {
        std::lock_guard<std::mutex> lock(cout_mutex);
        std::cout << "Текст сообщения пустой или содержит запрещённые символы.\n";
        return;
    }

    const std::string target_id(target_id_sv);
    if (target_id == my_id) {
        std::lock_guard<std::mutex> lock(cout_mutex);
        std::cout << "Нельзя отправить сообщение самому себе.\n";
        return;
    }

    const auto peer = peers.find(target_id);
    if (!peer.has_value()) {
        std::lock_guard<std::mutex> lock(cout_mutex);
        std::cout << "Пользователь " << target_id << " не найден в списке онлайн.\n";
        return;
    }

    const auto packet = ittop::buildMsg(my_id, my_nick, text_sv);
    if (!packet.has_value()) {
        std::lock_guard<std::mutex> lock(cout_mutex);
        std::cout << "Ошибка: сообщение превышает лимит 1024 байта.\n";
        return;
    }

    TcpClient client;
    const SendResult result = client.sendMessage(peer->ip, ittop::default_port, *packet);

    std::lock_guard<std::mutex> lock(cout_mutex);
    if (result.delivered) {
        std::cout << "доставлено (" << peer->nickname << ", " << peer->ip << ")\n";
    } else {
        std::cout << "не доставлено: " << result.reason << '\n';
    }
}

} // namespace

int main(int argc, char* argv[]) {
    net::initConsoleUtf8();
    net::WsaSession wsa;
    if (!wsa.isOk()) {
        return 1;
    }

    const std::string my_id(ittop::default_sender_id);
    const std::string my_nick(ittop::default_nickname);
    if (!ittop::isValidSenderId(my_id) || !ittop::isValidNickname(my_nick)) {
        std::cerr << "Некорректные параметры пользователя.\n";
        return 1;
    }

    const std::string broadcast_ip =
        (argc >= 2 && argv[1] != nullptr && argv[1][0] != '\0')
            ? argv[1]
            : std::string(ittop::default_broadcast);

    PeerManager peers;
    std::mutex cout_mutex;
    std::atomic<bool> stop{false};

    UdpSocket broadcaster_sock;
    if (!broadcaster_sock.openBroadcaster()) {
        return 1;
    }

    UdpSocket listener_sock;
    if (!listener_sock.openListener(ittop::default_port, 500)) {
        return 1;
    }

    TcpServer tcp_server(my_id, my_nick, cout_mutex);
    if (!tcp_server.start(ittop::default_port)) {
        return 1;
    }

    std::thread broadcaster_thread(
        runUdpBroadcaster,
        std::cref(broadcaster_sock),
        std::cref(broadcast_ip),
        std::cref(my_id),
        std::cref(my_nick),
        std::cref(stop));

    std::thread listener_thread(
        runUdpListener,
        std::cref(listener_sock),
        std::ref(peers),
        std::cref(my_id),
        std::cref(stop));

    std::thread server_thread(&TcpServer::run, &tcp_server, std::cref(stop));

    {
        std::lock_guard<std::mutex> lock(cout_mutex);
        std::cout << "ITTOP чат запущен: ID=" << my_id
                  << ", ник=" << my_nick
                  << ", порт=" << ittop::default_port
                  << ", broadcast=" << broadcast_ip << '\n';
        std::cout << "Команды: /list, /msg <SENDER_ID> <текст>, /exit\n";
    }

    std::string line;
    while (std::getline(std::cin, line)) {
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        if (line.empty()) {
            continue;
        }
        if (line == "/exit") {
            break;
        }
        if (line == "/list") {
            printPeers(peers, cout_mutex);
            continue;
        }
        if (line.rfind("/msg", 0) == 0 && (line.size() == 4 || line[4] == ' ')) {
            handleMsgCommand(std::string_view(line).substr(4), peers, my_id, my_nick, cout_mutex);
            continue;
        }

        std::lock_guard<std::mutex> lock(cout_mutex);
        std::cout << "Неизвестная команда. Доступны: /list, /msg <SENDER_ID> <текст>, /exit\n";
    }

    stop.store(true);
    broadcaster_thread.join();
    listener_thread.join();
    server_thread.join();

    std::lock_guard<std::mutex> lock(cout_mutex);
    std::cout << "Выход выполнен.\n";
    return 0;
}
