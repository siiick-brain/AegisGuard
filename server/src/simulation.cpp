#include "aegisguard/simulation.hpp"

#include "aegisguard/quadtree.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>
#include <stdexcept>

namespace aegisguard {
namespace {

bool finite_positive(double value) {
    return std::isfinite(value) && value > 0.0;
}

bool valid_position(Vec2 position, const SimulationConfig& config) {
    return std::isfinite(position.x) && std::isfinite(position.y) &&
           position.x >= 0.0 && position.x <= config.world_width &&
           position.y >= 0.0 && position.y <= config.world_height;
}

std::uint64_t duration_ticks(double seconds, double fixed_delta) {
    const double ticks = std::ceil(seconds / fixed_delta);
    if (ticks >= static_cast<double>(std::numeric_limits<std::uint64_t>::max())) {
        throw std::invalid_argument("deathmatch duration exceeds the tick range");
    }
    return static_cast<std::uint64_t>(ticks);
}

}  // namespace

Simulation::Simulation(SimulationConfig config) : config_(config) {
    if (!finite_positive(config_.world_width) ||
        !finite_positive(config_.world_height) ||
        !finite_positive(config_.max_speed) ||
        !finite_positive(config_.fixed_delta_seconds) ||
        !std::isfinite(config_.max_speed * config_.fixed_delta_seconds) ||
        !finite_positive(config_.weapon_range) ||
        !finite_positive(config_.target_radius) ||
        config_.weapon_damage == 0 ||
        config_.weapon_damage > kInitialPlayerHealth ||
        config_.maximum_rewind_ticks > 120 ||
        config_.respawn_delay_ticks == 0) {
        throw std::invalid_argument("simulation configuration must be finite and positive");
    }
    if (config_.deathmatch) {
        match_duration_ticks_ = duration_ticks(300, config_.fixed_delta_seconds);
        match_intermission_ticks_ = duration_ticks(10, config_.fixed_delta_seconds);
        match_protection_ticks_ = duration_ticks(2, config_.fixed_delta_seconds);
        config_.respawn_delay_ticks = duration_ticks(3, config_.fixed_delta_seconds);
    }
    record_snapshot();
}

SimulationError Simulation::add_player(std::uint64_t id, Vec2 position) {
    if (id == 0) {
        return SimulationError::invalid_player_id;
    }
    if (players_.contains(id)) {
        return SimulationError::duplicate_player;
    }
    if (!valid_position(position, config_)) {
        return SimulationError::invalid_position;
    }
    if (config_.deathmatch && players_.size() >= 8) {
        return SimulationError::match_full;
    }

    players_.emplace(id, PlayerState{id, position, {}, kInitialPlayerHealth});
    spawn_positions_.emplace(id, position);
    record_snapshot();
    return SimulationError::none;
}

SimulationError Simulation::step(std::span<const PlayerInput> inputs) {
    if (tick_ == std::numeric_limits<std::uint64_t>::max()) {
        return SimulationError::tick_overflow;
    }

    std::map<std::uint64_t, Vec2> movement_by_player;
    for (const PlayerInput& input : inputs) {
        if (!players_.contains(input.player_id)) {
            return SimulationError::unknown_player;
        }
        if (movement_by_player.contains(input.player_id)) {
            return SimulationError::duplicate_input;
        }
        if (!std::isfinite(input.movement.x) || !std::isfinite(input.movement.y) ||
            std::abs(input.movement.x) > 1.0 || std::abs(input.movement.y) > 1.0) {
            return SimulationError::invalid_input;
        }
        movement_by_player.emplace(input.player_id, input.movement);
    }

    for (auto& [id, state] : players_) {
        if (state.health == 0 || (config_.deathmatch &&
            (match_phase_ == MatchPhase::intermission || !match_connected_.contains(id)))) {
            state.velocity = {};
            continue;
        }
        const auto movement = movement_by_player.find(id);
        Vec2 velocity{};
        if (movement != movement_by_player.end()) {
            const double magnitude = std::hypot(movement->second.x, movement->second.y);
            const double scale = magnitude > 1.0 ? 1.0 / magnitude : 1.0;
            velocity = {
                movement->second.x * scale * config_.max_speed,
                movement->second.y * scale * config_.max_speed,
            };
        }

        state.velocity = velocity;
        state.position.x = std::clamp(
            state.position.x + velocity.x * config_.fixed_delta_seconds,
            0.0,
            config_.world_width);
        state.position.y = std::clamp(
            state.position.y + velocity.y * config_.fixed_delta_seconds,
            0.0,
            config_.world_height);
    }

    ++tick_;
    match_respawned_.clear();
    if (config_.deathmatch) {
        advance_match_round();
        if (match_phase_ != MatchPhase::playing) {
            record_snapshot();
            return SimulationError::none;
        }
    }
    for (auto respawn = respawn_ticks_.begin();
         respawn != respawn_ticks_.end();) {
        if (respawn->second > tick_) {
            ++respawn;
            continue;
        }
        PlayerState& state = players_.at(respawn->first);
        state.position = spawn_positions_.at(respawn->first);
        state.velocity = {};
        state.health = kInitialPlayerHealth;
        if (config_.deathmatch) {
            match_spawn_ticks_.insert_or_assign(state.id, tick_);
        }
        // Reported in every mode so the listener rebases the movement detector
        // after the server moves a player to its spawn point.
        match_respawned_.push_back(state.id);
        respawn = respawn_ticks_.erase(respawn);
    }
    record_snapshot();
    return SimulationError::none;
}

FireResult Simulation::fire(const FireIntent& intent) {
    const auto shooter = players_.find(intent.player_id);
    if (shooter == players_.end()) {
        return {SimulationError::unknown_player, std::nullopt};
    }
    if (shooter->second.health == 0) {
        return {SimulationError::player_dead, std::nullopt};
    }
    if (config_.deathmatch && (match_phase_ != MatchPhase::playing ||
        !match_connected_.contains(intent.player_id))) {
        return {SimulationError::match_inactive, std::nullopt};
    }
    if (!std::isfinite(intent.aim_angle_radians) ||
        intent.aim_angle_radians < 0.0 ||
        intent.aim_angle_radians >= 2.0 * std::numbers::pi) {
        return {SimulationError::invalid_fire_intent, std::nullopt};
    }
    if (intent.tick_reference > tick_) {
        return {SimulationError::future_fire_tick, std::nullopt};
    }
    if (tick_ - intent.tick_reference > config_.maximum_rewind_ticks) {
        return {SimulationError::stale_fire_tick, std::nullopt};
    }
    if (const auto spawn = match_spawn_ticks_.find(intent.player_id);
        spawn != match_spawn_ticks_.end() && spawn->second > intent.tick_reference) {
        return {SimulationError::stale_fire_tick, std::nullopt};
    }

    const auto snapshot = std::find_if(
        history_.begin(), history_.end(), [&intent](const Snapshot& entry) {
            return entry.tick == intent.tick_reference;
        });
    if (snapshot == history_.end()) {
        return {SimulationError::stale_fire_tick, std::nullopt};
    }
    const auto shooter_position = snapshot->living_players.find(intent.player_id);
    if (shooter_position == snapshot->living_players.end()) {
        return {SimulationError::player_dead, std::nullopt};
    }

    Quadtree spatial_index({
        0.0, 0.0, config_.world_width, config_.world_height});
    for (const auto& [player_id, position] : snapshot->living_players) {
        if (spatial_index.insert(player_id, {position.x, position.y}) !=
            SpatialError::none) {
            return {SimulationError::spatial_failure, std::nullopt};
        }
    }

    const Vec2 origin = shooter_position->second;
    const double direction_x = std::cos(intent.aim_angle_radians);
    const double direction_y = std::sin(intent.aim_angle_radians);
    const Vec2 endpoint{
        origin.x + direction_x * config_.weapon_range,
        origin.y + direction_y * config_.weapon_range};
    const auto candidates = spatial_index.query({
        std::min(origin.x, endpoint.x) - config_.target_radius,
        std::min(origin.y, endpoint.y) - config_.target_radius,
        std::max(origin.x, endpoint.x) + config_.target_radius,
        std::max(origin.y, endpoint.y) + config_.target_radius});
    if (candidates.error != SpatialError::none) {
        return {SimulationError::spatial_failure, std::nullopt};
    }

    std::optional<std::uint64_t> hit_player;
    double nearest_distance = std::numeric_limits<double>::infinity();
    for (const std::uint64_t candidate_id : candidates.entity_ids) {
        if (candidate_id == intent.player_id) {
            continue;
        }
        const auto current_target = players_.find(candidate_id);
        const auto historical_target =
            snapshot->living_players.find(candidate_id);
        if (current_target == players_.end() ||
            current_target->second.health == 0 ||
            historical_target == snapshot->living_players.end()) {
            continue;
        }
        if (config_.deathmatch) {
            const auto current_spawn = match_spawn_ticks_.find(candidate_id);
            if (!match_connected_.contains(candidate_id) || spawn_protected(candidate_id) ||
                (current_spawn != match_spawn_ticks_.end() &&
                 current_spawn->second > intent.tick_reference)) {
                continue;
            }
        }
        const double offset_x = historical_target->second.x - origin.x;
        const double offset_y = historical_target->second.y - origin.y;
        const double along = offset_x * direction_x + offset_y * direction_y;
        const double perpendicular =
            std::abs(offset_x * direction_y - offset_y * direction_x);
        if (along < 0.0 || along > config_.weapon_range ||
            perpendicular > config_.target_radius || along >= nearest_distance) {
            continue;
        }
        nearest_distance = along;
        hit_player = candidate_id;
    }

    if (!hit_player) {
        return {SimulationError::none, std::nullopt};
    }

    PlayerState& target = players_.at(*hit_player);
    const bool killed = target.health <= config_.weapon_damage;
    if (killed &&
        tick_ > std::numeric_limits<std::uint64_t>::max() -
                    config_.respawn_delay_ticks) {
        return {SimulationError::tick_overflow, std::nullopt};
    }
    const auto applied_damage = std::min(config_.weapon_damage, target.health);
    if (killed) {
        target.health = 0;
        respawn_ticks_.insert_or_assign(
            *hit_player, tick_ + config_.respawn_delay_ticks);
        record_snapshot();
        if (config_.deathmatch && ++match_scores_.at(intent.player_id) == 10) {
            finish_match_round();
        }
    } else {
        target.health -= config_.weapon_damage;
    }
    return {SimulationError::none, hit_player, applied_damage, killed};
}

std::optional<PlayerState> Simulation::player(std::uint64_t id) const {
    const auto found = players_.find(id);
    if (found == players_.end()) {
        return std::nullopt;
    }
    return found->second;
}

std::uint64_t Simulation::tick() const noexcept {
    return tick_;
}

double Simulation::fixed_delta_seconds() const noexcept {
    return config_.fixed_delta_seconds;
}

Vec2 Simulation::world_bounds() const noexcept {
    return {config_.world_width, config_.world_height};
}

void Simulation::set_match_connected(std::uint64_t id, bool connected) {
    if (!config_.deathmatch || !players_.contains(id)) {
        return;
    }
    if (!connected) {
        match_connected_.erase(id);
        return;
    }
    match_connected_.insert(id);
    if (match_phase_ == MatchPhase::playing) {
        match_scores_.try_emplace(id, 0);
    }
}

bool Simulation::deathmatch_enabled() const noexcept {
    return config_.deathmatch;
}

MatchPhase Simulation::match_phase() const noexcept {
    return match_phase_;
}

std::uint64_t Simulation::match_phase_tick() const noexcept {
    return match_phase_tick_;
}

std::vector<MatchScore> Simulation::match_ranking() const {
    std::vector<MatchScore> ranking;
    ranking.reserve(match_scores_.size());
    for (const auto& [id, kills] : match_scores_) {
        ranking.push_back({id, kills});
    }
    std::ranges::sort(ranking, [](const MatchScore& left, const MatchScore& right) {
        return left.kills == right.kills ? left.player_id < right.player_id
                                        : left.kills > right.kills;
    });
    return ranking;
}

const std::vector<std::uint64_t>& Simulation::match_respawned() const noexcept {
    return match_respawned_;
}

bool Simulation::spawn_protected(std::uint64_t id) const noexcept {
    const auto spawn = match_spawn_ticks_.find(id);
    return spawn != match_spawn_ticks_.end() && tick_ - spawn->second < match_protection_ticks_;
}

void Simulation::start_match_round() {
    match_phase_ = MatchPhase::playing;
    match_phase_tick_ = tick_;
    match_scores_.clear();
    match_spawn_ticks_.clear();
    respawn_ticks_.clear();
    history_.clear();
    for (auto& [id, state] : players_) {
        state = {id, spawn_positions_.at(id), {}, kInitialPlayerHealth};
    }
    for (const auto id : match_connected_) {
        match_scores_.try_emplace(id, 0);
    }
}

void Simulation::finish_match_round() noexcept {
    match_phase_ = MatchPhase::intermission;
    match_phase_tick_ = tick_;
}

void Simulation::advance_match_round() {
    if (match_phase_ == MatchPhase::intermission &&
        tick_ - match_phase_tick_ >= match_intermission_ticks_) {
        match_phase_ = MatchPhase::waiting;
        match_phase_tick_ = tick_;
    }
    if (match_phase_ == MatchPhase::waiting && match_connected_.size() >= 2) {
        start_match_round();
    } else if (match_phase_ == MatchPhase::playing &&
               tick_ - match_phase_tick_ >= match_duration_ticks_) {
        finish_match_round();
    }
}

AimGeometry Simulation::aim_geometry(std::uint64_t player_id, double yaw,
                                     std::optional<std::uint64_t> at_tick) const noexcept {
    const auto shooter = players_.find(player_id);
    if (shooter == players_.end() || shooter->second.health == 0 || !std::isfinite(yaw)) {
        return {};
    }
    const std::map<std::uint64_t, Vec2>* history = nullptr;
    if (at_tick) {
        const auto snapshot = std::find_if(history_.begin(), history_.end(),
            [&](const Snapshot& entry) { return entry.tick == *at_tick; });
        if (snapshot != history_.end() && snapshot->living_players.contains(player_id)) {
            history = &snapshot->living_players;
        }
    }
    const auto position_of = [&](std::uint64_t id, Vec2 current) {
        return history ? history->at(id) : current;
    };

    const Vec2 origin = position_of(player_id, shooter->second.position);
    const double direction_x = std::cos(yaw);
    const double direction_y = std::sin(yaw);
    double nearest = std::numeric_limits<double>::infinity();
    AimGeometry result;
    for (const auto& [id, target] : players_) {
        if (id == player_id || target.health == 0 || (history && !history->contains(id)) ||
            (config_.deathmatch && (!match_connected_.contains(id) || spawn_protected(id)))) {
            continue;
        }
        const Vec2 target_position = position_of(id, target.position);
        const double x = target_position.x - origin.x;
        const double y = target_position.y - origin.y;
        const double along = x * direction_x + y * direction_y;
        const double across = y * direction_x - x * direction_y;
        if (along <= config_.target_radius || along > config_.weapon_range ||
            along >= nearest || std::abs(across) > config_.target_radius) {
            continue;
        }
        nearest = along;
        const bool moving = std::hypot(target.velocity.x, target.velocity.y) >= 0.25;
        result = {id, std::atan2(across, along), moving};
    }
    return result;
}

void Simulation::record_snapshot() {
    Snapshot snapshot{tick_, {}};
    for (const auto& [player_id, state] : players_) {
        if (state.health > 0 && (!config_.deathmatch || match_connected_.contains(player_id))) {
            snapshot.living_players.emplace(player_id, state.position);
        }
    }
    if (!history_.empty() && history_.back().tick == tick_) {
        history_.back() = std::move(snapshot);
    } else {
        history_.push_back(std::move(snapshot));
    }
    const std::size_t maximum_history =
        static_cast<std::size_t>(config_.maximum_rewind_ticks + 1);
    while (history_.size() > maximum_history) {
        history_.pop_front();
    }
}

}  // namespace aegisguard
