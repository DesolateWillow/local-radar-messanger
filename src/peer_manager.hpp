#pragma once

#include <chrono>
#include <mutex>
#include <optional>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

// Информация об активном участнике сети
struct PeerInfo {
    std::string nickname;
    std::string ip;
    std::chrono::steady_clock::time_point last_seen{};
};

// Потокобезопасная таблица активных пиров (SenderID -> PeerInfo)
class PeerManager {
public:
    void upsert(const std::string& sender_id, const std::string& nickname, const std::string& ip);
    void remove(const std::string& sender_id);
    void removeExpired(std::chrono::seconds timeout);

    std::optional<PeerInfo> find(const std::string& sender_id) const;
    std::vector<std::pair<std::string, PeerInfo>> listPeers() const;

private:
    std::unordered_map<std::string, PeerInfo> peers_;
    mutable std::mutex mutex_;
};
