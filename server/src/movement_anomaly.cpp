#include "aegisguard/movement_anomaly.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <numeric>
#include <stdexcept>

namespace aegisguard {

void validate_movement_anomaly_config(const MovementAnomalyConfig& config) {
    if (!std::isfinite(config.maximum_speed) ||
        config.maximum_speed <= 0.0 ||
        !std::isfinite(config.position_latency_grace_seconds) ||
        config.position_latency_grace_seconds < 0.0 ||
        !std::isfinite(config.position_jitter_tolerance) ||
        config.position_jitter_tolerance < 0.0 ||
        !std::isfinite(config.teleport_distance_threshold) ||
        config.teleport_distance_threshold <=
            config.position_jitter_tolerance ||
        !std::isfinite(config.maximum_aim_rate_radians_per_second) ||
        config.maximum_aim_rate_radians_per_second <= 0.0 ||
        !std::isfinite(config.aim_latency_grace_seconds) ||
        config.aim_latency_grace_seconds < 0.0) {
        throw std::invalid_argument("movement anomaly configuration is invalid");
    }
}

MovementAnomalyDetector::MovementAnomalyDetector(
    MovementAnomalyConfig config,
    Vec2 initial_position,
    Clock::time_point now,
    double initial_aim_radians)
    : config_(config),
      previous_position_(initial_position),
      previous_aim_angle_(initial_aim_radians),
      previous_time_(now),
      position_time_(now) {
    validate_movement_anomaly_config(config_);
    if (!std::isfinite(initial_position.x) ||
        !std::isfinite(initial_position.y) || !std::isfinite(initial_aim_radians)) {
        throw std::invalid_argument("movement anomaly initial position is invalid");
    }
}

void MovementAnomalyDetector::expect_spawn(Vec2 position) noexcept {
    expected_spawn_ = position;
}

void MovementAnomalyDetector::expire_spawn() noexcept {
    expected_spawn_.reset();
}

MovementAnomaly MovementAnomalyDetector::observe(
    const MoveFrame& frame, Clock::time_point now) noexcept {
    if (!std::isfinite(frame.reported_position_x) ||
        !std::isfinite(frame.reported_position_y) ||
        !std::isfinite(frame.aim_angle_radians)) {
        return MovementAnomaly::invalid_sample;
    }
    if (now < previous_time_) {
        return MovementAnomaly::clock_regression;
    }
    if (expected_spawn_) {
        const double radius = std::min(config_.teleport_distance_threshold / 2.0,
            config_.position_jitter_tolerance +
                config_.maximum_speed * config_.position_latency_grace_seconds);
        if (std::hypot(frame.reported_position_x - expected_spawn_->x,
                       frame.reported_position_y - expected_spawn_->y) <= radius) {
            previous_position_ = *expected_spawn_;
            expected_spawn_.reset();
        }
    }
    const double elapsed = std::chrono::duration<double>(
        now - previous_time_).count();
    const double distance = std::hypot(
        frame.reported_position_x - previous_position_.x,
        frame.reported_position_y - previous_position_.y);
    if (distance > config_.teleport_distance_threshold) {
        return MovementAnomaly::teleport;
    }
    // Clients claim the last position the server sent, so a claim held still by a
    // snapshot stall may catch up all that movement in one frame.
    const double moving = std::chrono::duration<double>(now - position_time_).count();
    const double maximum_distance = config_.maximum_speed *
        (moving + config_.position_latency_grace_seconds) +
        config_.position_jitter_tolerance;
    if (distance > maximum_distance) {
        return MovementAnomaly::speed;
    }

    const double aim_delta = std::abs(std::remainder(
        frame.aim_angle_radians - previous_aim_angle_,
        2.0 * std::numbers::pi));
    const double maximum_aim_delta =
        config_.maximum_aim_rate_radians_per_second *
        (elapsed + config_.aim_latency_grace_seconds);
    if (aim_delta > maximum_aim_delta) {
        return MovementAnomaly::aim_snap;
    }

    previous_position_ = {
        frame.reported_position_x,
        frame.reported_position_y,
    };
    if (distance > 0.0) {
        position_time_ = now;
    }
    previous_aim_angle_ = frame.aim_angle_radians;
    previous_time_ = now;
    return MovementAnomaly::none;
}

InputTelemetry::InputTelemetry(MovementAnomalyConfig config) : config_(config) {
    validate_movement_anomaly_config(config_);
}

std::optional<RuleSignal> InputTelemetry::observe(
    const InputDecodeResult& input, Vec2 authoritative_position, Vec2 world_bounds,
    Clock::time_point now) noexcept {
    if (input.error != ProtocolError::none || (have_received_ && now < last_receive_)) {
        return std::nullopt;
    }
    last_receive_ = now;
    have_received_ = true;

    const double x = input.movement.reported_position_x;
    const double y = input.movement.reported_position_y;
    const double edge = config_.position_jitter_tolerance;
    const bool outside = x < -edge || x > world_bounds.x + edge ||
                         y < -edge || y > world_bounds.y + edge;
    // Honest clients claim a position the server held recently, so a lagging
    // claim still lies on the track. Distance from it needs no latency grace.
    track_.push_back(authoritative_position);
    if (track_.size() > kTrackLength) {
        track_.pop_front();
    }
    double drift = std::hypot(x - track_.front().x, y - track_.front().y);
    for (std::size_t i = 1; i < track_.size(); ++i) {
        const Vec2 a = track_[i - 1];
        const Vec2 b = track_[i];
        const double dx = b.x - a.x;
        const double dy = b.y - a.y;
        const double length = dx * dx + dy * dy;
        const double t = length == 0.0 ? 0.0
            : std::clamp(((x - a.x) * dx + (y - a.y) * dy) / length, 0.0, 1.0);
        drift = std::min(drift, std::hypot(x - (a.x + t * dx), y - (a.y + t * dy)));
    }
    constexpr double kTrackTolerance = 0.5;
    const auto sustained = [](unsigned& samples, bool exceeds_threshold) {
        samples = exceeds_threshold ? samples + 1 : 0;
        if (samples == 3) {
            samples = 0;
            return true;
        }
        return false;
    };
    const bool wall_signal = sustained(outside_samples_, outside);
    bool drifted = !outside && drift > kTrackTolerance;
    if (spawn_pending_) {
        spawn_pending_ = drifted;
        drifted = false;
    }
    const bool desync_signal = sustained(desync_samples_, drifted);

    const auto stamp = input.client_time_ms;
    bool timestamp_signal = false;
    if (stamp != 0) {
        if (last_client_time_ms_ != 0) {
            const auto server_ms = std::chrono::duration<double, std::milli>(
                now - last_client_receive_).count();
            timestamp_signal = stamp < last_client_time_ms_ ||
                (stamp > last_client_time_ms_ &&
                 static_cast<double>(stamp - last_client_time_ms_) > server_ms + 5000.0);
        }
        if (!timestamp_signal) {
            last_client_time_ms_ = stamp;
            last_client_receive_ = now;
        }
    }
    if (wall_signal) {
        return RuleSignal::outside_world_bounds;
    }
    if (desync_signal) {
        return RuleSignal::claimed_position_desync;
    }
    if (timestamp_signal) {
        return RuleSignal::client_timestamp_anomaly;
    }
    return std::nullopt;
}

AimObservations InputTelemetry::observe_aim(
    AimGeometry geometry, bool fired, Clock::time_point now) noexcept {
    if (geometry.target_id == 0 || !std::isfinite(geometry.signed_error)) {
        // A shot with no target in reach says nothing about aim. Resetting
        // here let a cheater erase precision evidence with one blank shot.
        aim_target_ = 0;
        return {};
    }
    if (geometry.target_id != aim_target_ || now < first_aligned_) {
        aim_target_ = geometry.target_id;
        first_aligned_ = now;
        recorded_reaction_ = false;
    }
    if (!geometry.target_moving) {
        // A target that pauses keeps the same alignment. Restarting the clock here
        // measured an honest shot just after the target moved off as a fast reaction.
        // A shot at a still target is not judged, but it uses up this alignment.
        recorded_reaction_ = recorded_reaction_ || fired;
        return {};
    }
    if (!fired) {
        return {};
    }

    AimObservations result;
    aim_errors_[aim_count_++] = geometry.signed_error;
    if (aim_count_ == aim_errors_.size()) {
        // At least 6 of 8 on-target shots within 1 mrad of the target centre, judged at
        // the reported tick. A count tolerates one stray shot that a mean would not.
        const auto near_perfect = std::count_if(aim_errors_.begin(), aim_errors_.end(),
            [](double error) { return std::abs(error) <= 0.001; });
        result.precision = near_perfect >= 6;
        aim_count_ = 0;
    }

    if (!recorded_reaction_) {
        recorded_reaction_ = true;
        // Server receipt time from the crosshair reaching the target to the shot. The
        // client cannot fake it. At least 7 of 8 reactions at 100 ms or less is
        // faster than human visual reaction. A count also tolerates network jitter.
        // The latest 8 are judged after every reaction, so a near miss is not thrown
        // away. A flag clears the history so one burst cannot flag twice.
        reaction_seconds_[reaction_next_] =
            std::chrono::duration<double>(now - first_aligned_).count();
        reaction_next_ = (reaction_next_ + 1) % reaction_seconds_.size();
        reaction_count_ = std::min(reaction_count_ + 1, reaction_seconds_.size());
        if (reaction_count_ == reaction_seconds_.size()) {
            const auto fast = std::count_if(reaction_seconds_.begin(), reaction_seconds_.end(),
                [](double seconds) { return seconds <= 0.1; });
            result.trigger_timing = fast >= 7;
            if (result.trigger_timing) {
                reaction_count_ = 0;
            }
        }
    }
    return result;
}

}  // namespace aegisguard
