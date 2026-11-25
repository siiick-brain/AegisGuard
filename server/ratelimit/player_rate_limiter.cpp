#include "player_rate_limiter.h"

#include <stdexcept>

namespace aegisguard::net {

PlayerRateLimiter::PlayerRateLimiter(
    std::size_t limit, Clock::duration window, std::size_t maximum_players)
    : limit_(limit), window_(window), maximum_players_(maximum_players) {
    if (limit == 0 || window <= Clock::duration::zero() || maximum_players == 0) {
        throw std::invalid_argument("player rate limit requires positive bounds");
    }
}

bool PlayerRateLimiter::expired(const Window& state, Clock::time_point now) const {
    return state.start <= Clock::time_point::max() - window_ &&
           now >= state.start + window_;
}

PlayerRateDecision PlayerRateLimiter::consume(std::uint64_t player_id, Clock::time_point now) {
    if (player_id == 0) {
        return PlayerRateDecision::invalid_player;
    }
    if (latest_time_ && now < *latest_time_) {
        now = *latest_time_;
    }
    latest_time_ = now;

    auto player = players_.find(player_id);
    if (player == players_.end()) {
        if (players_.size() >= maximum_players_) {
            std::erase_if(players_, [&](const auto& entry) { return expired(entry.second, now); });
            if (players_.size() >= maximum_players_) {
                return PlayerRateDecision::rate_limited;
            }
        }
        player = players_.try_emplace(player_id, Window{now}).first;
    }

    auto& state = player->second;
    if (expired(state, now)) {
        state = Window{now};
    }
    if (state.accepted >= limit_) {
        return PlayerRateDecision::rate_limited;
    }
    ++state.accepted;
    return PlayerRateDecision::allowed;
}

}  // namespace aegisguard::net
