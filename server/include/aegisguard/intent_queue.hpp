#pragma once

#include "aegisguard/simulation.hpp"

#include <cstddef>
#include <deque>
#include <stdexcept>

namespace aegisguard {

inline constexpr std::size_t kMaximumQueuedIntentsPerPlayer = 1024;

class IntentQueue {
public:
    struct Intent {
        Vec2 movement;
        std::uint64_t sequence{};
        std::uint16_t yaw{};
    };
    explicit IntentQueue(std::size_t capacity) : capacity_(capacity) {
        if (capacity_ == 0) {
            throw std::invalid_argument("intent queue capacity must be positive");
        }
    }

    [[nodiscard]] bool enqueue(Vec2 movement, std::uint64_t sequence = 0,
                               std::uint16_t yaw = 0) {
        if (pending_.size() >= capacity_) {
            return false;
        }
        pending_.push_back({movement, sequence, yaw});
        return true;
    }

    [[nodiscard]] Vec2 advance_tick() {
        if (!pending_.empty()) {
            current_ = pending_.front();
            pending_.pop_front();
        }
        return current_.movement;
    }

    [[nodiscard]] const Intent& current() const noexcept { return current_; }

    [[nodiscard]] std::size_t pending_size() const noexcept {
        return pending_.size();
    }

private:
    std::size_t capacity_;
    std::deque<Intent> pending_;
    Intent current_{};
};

}  // namespace aegisguard
