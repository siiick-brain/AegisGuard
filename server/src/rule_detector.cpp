#include "aegisguard/rule_detector.hpp"

#include <algorithm>
#include <array>
#include <iterator>
#include <stdexcept>

namespace aegisguard {
namespace {

RecommendedAction recommended_action(
    std::size_t observations, bool corroborated, const RuleDetectorConfig& config) noexcept {
    if (corroborated && observations >= config.disconnect_threshold) {
        return RecommendedAction::disconnect;
    }
    if (observations >= config.throttle_threshold) {
        return RecommendedAction::throttle;
    }
    if (observations >= config.review_threshold) {
        return RecommendedAction::review;
    }
    return RecommendedAction::observe;
}

bool is_statistical(RuleSignal signal) noexcept {
    return signal == RuleSignal::aim_precision_anomaly ||
           signal == RuleSignal::trigger_timing_anomaly;
}

}  // namespace

std::string_view rule_signal_id(RuleSignal signal) noexcept {
    constexpr std::array<std::string_view, 13> ids{
        "movement_out_of_range", "replayed_sequence", "movement_rate_exceeded",
        "speed_exceeded", "teleport_distance_exceeded", "aim_snap_exceeded",
        "ip_rate_exceeded", "movement_intent_queue_full", "claimed_position_desync",
        "outside_world_bounds", "client_timestamp_anomaly", "aim_precision_anomaly",
        "trigger_timing_anomaly",
    };
    const auto index = static_cast<std::size_t>(signal);
    return index < ids.size() ? ids[index] : "unknown";
}

std::string_view rule_signal_description(RuleSignal signal) noexcept {
    switch (signal) {
        case RuleSignal::movement_out_of_range:
            return "Movement components exceeded the normalized input range.";
        case RuleSignal::replayed_sequence:
            return "A movement frame reused or preceded an accepted sequence.";
        case RuleSignal::movement_rate_exceeded:
            return "Movement frames exceeded the configured token-bucket rate.";
        case RuleSignal::speed_exceeded:
            return "Reported movement exceeded the speed bound with latency tolerance.";
        case RuleSignal::teleport_distance_exceeded:
            return "Reported position exceeded the configured teleport distance.";
        case RuleSignal::aim_snap_exceeded:
            return "Aim angle changed faster than the configured angular rate.";
        case RuleSignal::ip_rate_exceeded:
            return "Movement frames exceeded the shared rate limit for the source IP.";
        case RuleSignal::movement_intent_queue_full:
            return "The bounded per-player movement intent queue is full.";
        case RuleSignal::claimed_position_desync:
            return "Reported position diverged from server state across multiple inputs.";
        case RuleSignal::outside_world_bounds:
            return "Reported position stayed outside the server world bounds.";
        case RuleSignal::client_timestamp_anomaly:
            return "Client time regressed or advanced far beyond elapsed server time.";
        case RuleSignal::aim_precision_anomaly:
            return "Shot angles stayed unusually close to a moving target center.";
        case RuleSignal::trigger_timing_anomaly:
            return "Shot reactions to moving targets were repeatedly early and consistent.";
    }
    return "Unknown rule signal.";
}

RuleDetector::RuleDetector(RuleDetectorConfig config) : config_(config) {
    if (config_.window_ticks == 0 || config_.statistical_window_ticks < config_.window_ticks ||
        config_.review_threshold == 0 ||
        config_.review_threshold >= config_.throttle_threshold ||
        config_.throttle_threshold >= config_.disconnect_threshold ||
        config_.disconnect_threshold > kMaximumRuleDisconnectThreshold ||
        config_.maximum_tracked_players == 0 ||
        config_.maximum_tracked_players > kMaximumTrackedRulePlayers) {
        throw std::invalid_argument("rule detector configuration is invalid");
    }
}

RuleObservationResult RuleDetector::observe(
    std::uint64_t player_id, RuleSignal signal, std::uint64_t tick) {
    if (player_id == 0) {
        return {RuleDetectorError::invalid_player_id, std::nullopt};
    }

    prune(tick);
    auto history = histories_.find(player_id);
    if (history != histories_.end() && tick < history->second.last_tick) {
        return {RuleDetectorError::tick_regression, std::nullopt};
    }

    bool truncated = false;
    if (history == histories_.end()) {
        if (histories_.size() >= config_.maximum_tracked_players) {
            auto oldest = histories_.begin();
            for (auto candidate = std::next(histories_.begin());
                 candidate != histories_.end(); ++candidate) {
                if (candidate->second.last_tick < oldest->second.last_tick) {
                    oldest = candidate;
                }
            }
            histories_.erase(oldest);
            truncated = true;
        }
        history = histories_.try_emplace(player_id).first;
    }

    PlayerHistory& player_history = history->second;
    player_history.last_tick = tick;
    player_history.history_truncated =
        player_history.history_truncated || truncated;

    auto& signal_ticks = player_history.ticks_by_signal[signal];
    // A statistical aim signal summarises 8 shots, so it counts as two observations:
    // one window reaches review and disconnect still needs a second rule.
    const int weight = is_statistical(signal) ? 2 : 1;
    for (int copy = 0; copy < weight; ++copy) {
        signal_ticks.push_back(tick);
        if (signal_ticks.size() > config_.disconnect_threshold) {
            signal_ticks.pop_front();
        }
    }
    const std::size_t count = signal_ticks.size();
    const bool corroborated = count >= config_.disconnect_threshold &&
        std::ranges::any_of(player_history.ticks_by_signal, [&](const auto& rule) {
            return rule.first != signal && rule.second.size() >= config_.review_threshold;
        });
    const bool other_player_history_evicted = player_history.history_truncated;
    player_history.history_truncated = false;

    return {
        RuleDetectorError::none,
        RuleFinding{
            1,
            player_id,
            signal,
            tick,
            count,
            rule_signal_description(signal),
            recommended_action(count, corroborated, config_),
            RecommendedAction::observe,
            other_player_history_evicted,
        },
    };
}

void RuleDetector::prune(std::uint64_t tick) {
    for (auto player = histories_.begin(); player != histories_.end();) {
        for (auto signal = player->second.ticks_by_signal.begin();
             signal != player->second.ticks_by_signal.end();) {
            auto& signal_ticks = signal->second;
            const auto window = is_statistical(signal->first)
                ? config_.statistical_window_ticks : config_.window_ticks;
            while (!signal_ticks.empty() &&
                   tick >= signal_ticks.front() &&
                   tick - signal_ticks.front() > window) {
                signal_ticks.pop_front();
            }
            if (signal_ticks.empty()) {
                signal = player->second.ticks_by_signal.erase(signal);
            } else {
                ++signal;
            }
        }
        if (player->second.ticks_by_signal.empty()) {
            player = histories_.erase(player);
        } else {
            ++player;
        }
    }
}

}  // namespace aegisguard
