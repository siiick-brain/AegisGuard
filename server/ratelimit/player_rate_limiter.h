#pragma once

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>

namespace aegisguard::net {

enum class PlayerRateDecision { allowed, rate_limited, invalid_player };

class PlayerRateLimiter {
public:
    using Clock = std::chrono::steady_clock;

    PlayerRateLimiter(std::size_t limit, Clock::duration window, std::size_t maximum_players);

    [[nodiscard]] PlayerRateDecision consume(std::uint64_t player_id, Clock::time_point now);

private:
    struct Window {
        Clock::time_point start;
        std::size_t accepted{};
    };

    [[nodiscard]] bool expired(const Window& state, Clock::time_point now) const;

    std::size_t limit_;
    Clock::duration window_;
    std::size_t maximum_players_;
    std::optional<Clock::time_point> latest_time_;
    std::map<std::uint64_t, Window> players_;
};

}  // namespace aegisguard::net
