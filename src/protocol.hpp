#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace ittop {

inline constexpr std::string_view signature = "ITTOP";
inline constexpr std::string_view version = "1";
inline constexpr std::uint16_t default_port = 49500;
inline constexpr std::size_t max_packet_bytes = 1024;
inline constexpr std::size_t min_nick_codepoints = 2;
inline constexpr std::size_t max_nick_codepoints = 20;
inline constexpr std::string_view default_sender_id = "3317";
inline constexpr std::string_view default_nickname = "desolate";
inline constexpr std::string_view default_broadcast = "255.255.255.255";

enum class Transport {
    Udp,
    Tcp
};

enum class PacketType {
    Hello,
    Bye,
    Msg,
    Ack
};

struct Packet {
    PacketType type{};
    std::string sender_id;
    std::string nickname;
    std::string payload;
};

// Преобразование типа пакета в строку протокола и обратно
std::string_view packetTypeToString(PacketType type) noexcept;
std::optional<PacketType> parsePacketType(std::string_view text) noexcept;
bool isTypeAllowed(PacketType type, Transport transport) noexcept;

// Валидация полей и подсчёт кодовых точек UTF-8
std::optional<std::size_t> countUtf8Codepoints(std::string_view text) noexcept;
bool isValidSenderId(std::string_view sender_id) noexcept;
bool isValidNickname(std::string_view nickname) noexcept;
bool isValidMsgPayload(std::string_view payload) noexcept;

// Сборка и разбор пакетов без сетевого ввода-вывода
std::optional<std::string> buildPacket(const Packet& packet, Transport transport) noexcept;
std::optional<std::string> buildHello(std::string_view sender_id, std::string_view nickname) noexcept;
std::optional<std::string> buildBye(std::string_view sender_id, std::string_view nickname) noexcept;
std::optional<std::string> buildMsg(std::string_view sender_id,
                                    std::string_view nickname,
                                    std::string_view text) noexcept;
std::optional<std::string> buildAck(std::string_view sender_id, std::string_view nickname) noexcept;

std::optional<Packet> parsePacket(std::string_view raw, Transport transport) noexcept;

} // namespace ittop
