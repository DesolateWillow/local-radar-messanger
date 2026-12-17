#include "peer_manager.hpp"

#include <algorithm>

void PeerManager::upsert(const std::string& sender_id, const std::string& nickname, const std::string& ip) {
    const auto now = std::chrono::steady_clock::now();
    std::lock_guard<std::mutex> lock(mutex_);
    peers_[sender_id] = PeerInfo{nickname, ip, now};
}

void PeerManager::remove(const std::string& sender_id) {
    std::lock_guard<std::mutex> lock(mutex_);
    peers_.erase(sender_id);
}

void PeerManager::removeExpired(std::chrono::seconds timeout) {
    const auto now = std::chrono::steady_clock::now();
    std::lock_guard<std::mutex> lock(mutex_);
    for (auto it = peers_.begin(); it != peers_.end();) {
        if (now - it->second.last_seen > timeout) {
            it = peers_.erase(it);
        } else {
            ++it;
        }
    }
}

std::optional<PeerInfo> PeerManager::find(const std::string& sender_id) const {
    std::lock_guard<std::mutex> lock(mutex_);
    const auto it = peers_.find(sender_id);
    if (it == peers_.end()) {
        return std::nullopt;
    }
    return it->second;
}

std::vector<std::pair<std::string, PeerInfo>> PeerManager::listPeers() const {
    std::vector<std::pair<std::string, PeerInfo>> result;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        result.reserve(peers_.size());
        for (const auto& entry : peers_) {
            result.push_back(entry);
        }
    }
    std::sort(result.begin(), result.end(), [](const auto& a, const auto& b) {
        return a.first < b.first;
    });
    return result;
}
