#include "protocol.hpp"

#include <array>

namespace ittop {

namespace {

bool isAsciiDigit(char ch) noexcept {
    return ch >= '0' && ch <= '9';
}

bool containsControlChars(std::string_view text, bool forbid_pipe) noexcept {
    for (char ch : text) {
        if (ch == '\0' || ch == '\r' || ch == '\n') {
            return true;
        }
        if (forbid_pipe && ch == '|') {
            return true;
        }
    }
    return false;
}

bool isContinuationByte(unsigned char byte) noexcept {
    return (byte & 0xC0u) == 0x80u;
}

} // namespace

std::string_view packetTypeToString(PacketType type) noexcept {
    switch (type) {
    case PacketType::Hello:
        return "HELLO";
    case PacketType::Bye:
        return "BYE";
    case PacketType::Msg:
        return "MSG";
    case PacketType::Ack:
        return "ACK";
    }
    return "";
}

std::optional<PacketType> parsePacketType(std::string_view text) noexcept {
    if (text == "HELLO") {
        return PacketType::Hello;
    }
    if (text == "BYE") {
        return PacketType::Bye;
    }
    if (text == "MSG") {
        return PacketType::Msg;
    }
    if (text == "ACK") {
        return PacketType::Ack;
    }
    return std::nullopt;
}

bool isTypeAllowed(PacketType type, Transport transport) noexcept {
    if (transport == Transport::Udp) {
        return type == PacketType::Hello || type == PacketType::Bye;
    }
    return type == PacketType::Msg || type == PacketType::Ack;
}

std::optional<std::size_t> countUtf8Codepoints(std::string_view text) noexcept {
    std::size_t count = 0;
    std::size_t i = 0;

    while (i < text.size()) {
        const unsigned char b0 = static_cast<unsigned char>(text[i]);

        if (b0 <= 0x7Fu) {
            i += 1;
        } else if ((b0 & 0xE0u) == 0xC0u) {
            if (i + 1 >= text.size()) {
                return std::nullopt;
            }
            const unsigned char b1 = static_cast<unsigned char>(text[i + 1]);
            if (!isContinuationByte(b1)) {
                return std::nullopt;
            }
            const std::uint32_t cp =
                (static_cast<std::uint32_t>(b0 & 0x1Fu) << 6) |
                static_cast<std::uint32_t>(b1 & 0x3Fu);
            if (cp < 0x80u) {
                return std::nullopt;
            }
            i += 2;
        } else if ((b0 & 0xF0u) == 0xE0u) {
            if (i + 2 >= text.size()) {
                return std::nullopt;
            }
            const unsigned char b1 = static_cast<unsigned char>(text[i + 1]);
            const unsigned char b2 = static_cast<unsigned char>(text[i + 2]);
            if (!isContinuationByte(b1) || !isContinuationByte(b2)) {
                return std::nullopt;
            }
            const std::uint32_t cp =
                (static_cast<std::uint32_t>(b0 & 0x0Fu) << 12) |
                (static_cast<std::uint32_t>(b1 & 0x3Fu) << 6) |
                static_cast<std::uint32_t>(b2 & 0x3Fu);
            if (cp < 0x800u || (cp >= 0xD800u && cp <= 0xDFFFu)) {
                return std::nullopt;
            }
            i += 3;
        } else if ((b0 & 0xF8u) == 0xF0u) {
            if (i + 3 >= text.size()) {
                return std::nullopt;
            }
            const unsigned char b1 = static_cast<unsigned char>(text[i + 1]);
            const unsigned char b2 = static_cast<unsigned char>(text[i + 2]);
            const unsigned char b3 = static_cast<unsigned char>(text[i + 3]);
            if (!isContinuationByte(b1) || !isContinuationByte(b2) || !isContinuationByte(b3)) {
                return std::nullopt;
            }
            const std::uint32_t cp =
                (static_cast<std::uint32_t>(b0 & 0x07u) << 18) |
                (static_cast<std::uint32_t>(b1 & 0x3Fu) << 12) |
                (static_cast<std::uint32_t>(b2 & 0x3Fu) << 6) |
                static_cast<std::uint32_t>(b3 & 0x3Fu);
            if (cp < 0x10000u || cp > 0x10FFFFu) {
                return std::nullopt;
            }
            i += 4;
        } else {
            return std::nullopt;
        }

        ++count;
    }

    return count;
}

bool isValidSenderId(std::string_view sender_id) noexcept {
    if (sender_id.empty()) {
        return false;
    }

    std::size_t i = 0;
    while (i < sender_id.size() && isAsciiDigit(sender_id[i])) {
        ++i;
    }
    if (i == 0) {
        return false;
    }
    if (i == sender_id.size()) {
        return true;
    }

    // Допускается ровно один суффикс вида _N (цифры после подчёркивания)
    if (sender_id[i] != '_') {
        return false;
    }
    ++i;
    if (i == sender_id.size()) {
        return false;
    }
    while (i < sender_id.size()) {
        if (!isAsciiDigit(sender_id[i])) {
            return false;
        }
        ++i;
    }
    return true;
}

bool isValidNickname(std::string_view nickname) noexcept {
    if (containsControlChars(nickname, true)) {
        return false;
    }
    const auto codepoints = countUtf8Codepoints(nickname);
    if (!codepoints.has_value()) {
        return false;
    }
    return *codepoints >= min_nick_codepoints && *codepoints <= max_nick_codepoints;
}

bool isValidMsgPayload(std::string_view payload) noexcept {
    if (payload.empty()) {
        return false;
    }
    return !containsControlChars(payload, false);
}

std::optional<std::string> buildPacket(const Packet& packet, Transport transport) noexcept {
    try {
        if (!isTypeAllowed(packet.type, transport)) {
            return std::nullopt;
        }
        if (!isValidSenderId(packet.sender_id) || !isValidNickname(packet.nickname)) {
            return std::nullopt;
        }

        if (packet.type == PacketType::Msg) {
            if (!isValidMsgPayload(packet.payload)) {
                return std::nullopt;
            }
        } else if (!packet.payload.empty()) {
            return std::nullopt;
        }

        const std::string_view type_str = packetTypeToString(packet.type);
        const std::size_t suffix_len = (transport == Transport::Tcp) ? 1 : 0;
        const std::size_t total_len =
            signature.size() + 1 + version.size() + 1 + type_str.size() + 1 +
            packet.sender_id.size() + 1 + packet.nickname.size() + 1 +
            packet.payload.size() + suffix_len;

        if (total_len > max_packet_bytes) {
            return std::nullopt;
        }

        std::string result;
        result.reserve(total_len);
        result.append(signature);
        result.push_back('|');
        result.append(version);
        result.push_back('|');
        result.append(type_str);
        result.push_back('|');
        result.append(packet.sender_id);
        result.push_back('|');
        result.append(packet.nickname);
        result.push_back('|');
        result.append(packet.payload);
        if (transport == Transport::Tcp) {
            result.push_back('\n');
        }
        return result;
    } catch (...) {
        return std::nullopt;
    }
}

std::optional<std::string> buildHello(std::string_view sender_id, std::string_view nickname) noexcept {
    try {
        return buildPacket(
            Packet{PacketType::Hello, std::string(sender_id), std::string(nickname), {}},
            Transport::Udp);
    } catch (...) {
        return std::nullopt;
    }
}

std::optional<std::string> buildBye(std::string_view sender_id, std::string_view nickname) noexcept {
    try {
        return buildPacket(
            Packet{PacketType::Bye, std::string(sender_id), std::string(nickname), {}},
            Transport::Udp);
    } catch (...) {
        return std::nullopt;
    }
}

std::optional<std::string> buildMsg(std::string_view sender_id,
                                     std::string_view nickname,
                                     std::string_view text) noexcept {
    try {
        return buildPacket(
            Packet{PacketType::Msg, std::string(sender_id), std::string(nickname), std::string(text)},
            Transport::Tcp);
    } catch (...) {
        return std::nullopt;
    }
}

std::optional<std::string> buildAck(std::string_view sender_id, std::string_view nickname) noexcept {
    try {
        return buildPacket(
            Packet{PacketType::Ack, std::string(sender_id), std::string(nickname), {}},
            Transport::Tcp);
    } catch (...) {
        return std::nullopt;
    }
}

std::optional<Packet> parsePacket(std::string_view raw, Transport transport) noexcept {
    try {
        if (raw.empty() || raw.size() > max_packet_bytes) {
            return std::nullopt;
        }
        if (raw.find('\0') != std::string_view::npos) {
            return std::nullopt;
        }

        if (transport == Transport::Tcp) {
            if (raw.back() != '\n') {
                return std::nullopt;
            }
            raw.remove_suffix(1);
        }

        if (raw.find('\r') != std::string_view::npos || raw.find('\n') != std::string_view::npos) {
            return std::nullopt;
        }

        // Делим строго по первым пяти '|', чтобы символ '|' внутри MSG сохранялся
        std::array<std::size_t, 5> sep{};
        std::size_t search_pos = 0;
        for (std::size_t i = 0; i < sep.size(); ++i) {
            const std::size_t found = raw.find('|', search_pos);
            if (found == std::string_view::npos) {
                return std::nullopt;
            }
            sep[i] = found;
            search_pos = found + 1;
        }

        const std::string_view sig = raw.substr(0, sep[0]);
        const std::string_view ver = raw.substr(sep[0] + 1, sep[1] - sep[0] - 1);
        const std::string_view type_sv = raw.substr(sep[1] + 1, sep[2] - sep[1] - 1);
        const std::string_view sender_id = raw.substr(sep[2] + 1, sep[3] - sep[2] - 1);
        const std::string_view nickname = raw.substr(sep[3] + 1, sep[4] - sep[3] - 1);
        const std::string_view payload = raw.substr(sep[4] + 1);

        if (sig != signature || ver != version) {
            return std::nullopt;
        }

        const auto type = parsePacketType(type_sv);
        if (!type.has_value() || !isTypeAllowed(*type, transport)) {
            return std::nullopt;
        }
        if (!isValidSenderId(sender_id) || !isValidNickname(nickname)) {
            return std::nullopt;
        }

        if (*type == PacketType::Msg) {
            if (!isValidMsgPayload(payload)) {
                return std::nullopt;
            }
        } else if (!payload.empty()) {
            return std::nullopt;
        }

        return Packet{
            *type,
            std::string(sender_id),
            std::string(nickname),
            std::string(payload)
        };
    } catch (...) {
        return std::nullopt;
    }
}

} // namespace ittop
