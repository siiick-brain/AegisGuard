#include "aegisguard/network_service.hpp"

#include "aegisguard/json_log.hpp"
#include "aegisguard/intent_queue.hpp"
#include "aegisguard/ip_rate_limiter.hpp"
#include "aegisguard/protocol.hpp"
#include "../game/combat.h"
#include "../game/evidence.h"
#include "../net/replication.h"
#include "../ratelimit/player_rate_limiter.h"

#include <openssl/crypto.h>
#include <openssl/rand.h>
#include <openssl/ssl.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <iostream>
#include <limits>
#include <numbers>
#include <map>
#include <set>
#include <stdexcept>
#include <string_view>
#include <syncstream>
#include <utility>
#include <vector>

namespace aegisguard {
namespace {

using Tcp = asio::ip::tcp;
using SteadyClock = std::chrono::steady_clock;

constexpr std::size_t kCredentialSize = SessionCredential{}.size();
constexpr int kGameSendBufferBytes = 4096;
constexpr std::uint16_t kPlayerRateRejectReason = 1;
constexpr std::uint16_t kFireOutOfWindowRejectReason = 2;
constexpr std::uint16_t kFireRateRejectReason = 3;
constexpr std::uint16_t kInvalidFireRejectReason = 4;

std::uint16_t fire_reject_reason(FireRejection rejection) {
    if (rejection == FireRejection::out_of_window) {
        return kFireOutOfWindowRejectReason;
    }
    if (rejection == FireRejection::rate_limited) {
        return kFireRateRejectReason;
    }
    return kInvalidFireRejectReason;
}

std::int32_t wire_position(double coordinate) {
    return static_cast<std::int32_t>(std::clamp(std::round(coordinate * 1000.0),
        static_cast<double>(std::numeric_limits<std::int32_t>::min()),
        static_cast<double>(std::numeric_limits<std::int32_t>::max())));
}

std::error_code service_error() {
    return std::make_error_code(std::errc::state_not_recoverable);
}

std::string opaque_evidence_session() {
    std::array<unsigned char, 16> identifier{};
    if (RAND_bytes(identifier.data(), static_cast<int>(identifier.size())) != 1) {
        return {};
    }
    constexpr std::string_view hex = "0123456789abcdef";
    std::string encoded;
    encoded.reserve(identifier.size() * 2);
    for (const auto byte : identifier) {
        encoded.push_back(hex[byte >> 4]);
        encoded.push_back(hex[byte & 0x0f]);
    }
    return encoded;
}

std::optional<RuleSignal> movement_rule_signal(MovementAnomaly anomaly) {
    switch (anomaly) {
        case MovementAnomaly::none:
        case MovementAnomaly::invalid_sample:
        case MovementAnomaly::clock_regression:
            return std::nullopt;
        case MovementAnomaly::speed:
            return RuleSignal::speed_exceeded;
        case MovementAnomaly::teleport:
            return RuleSignal::teleport_distance_exceeded;
        case MovementAnomaly::aim_snap:
            return RuleSignal::aim_snap_exceeded;
    }
    return std::nullopt;
}

void configure_tls(asio::ssl::context& context) {
    SSL_CTX* native_context = context.native_handle();
    if (SSL_CTX_set_min_proto_version(native_context, TLS1_3_VERSION) != 1 ||
        SSL_CTX_set_max_proto_version(native_context, TLS1_3_VERSION) != 1) {
        throw std::runtime_error("could not restrict the TLS context to TLS 1.3");
    }
    constexpr auto required_options =
        SSL_OP_NO_COMPRESSION | SSL_OP_NO_RENEGOTIATION;
    if ((SSL_CTX_set_options(native_context, required_options) &
         required_options) != required_options) {
        throw std::runtime_error("could not apply required TLS context options");
    }
}

NetworkServiceConfig validate_config(
    NetworkServiceConfig config,
    double fixed_delta_seconds,
    const std::shared_ptr<asio::io_context>& io_context,
    const std::shared_ptr<asio::ssl::context>& tls_context) {
    const auto tick_interval =
        std::chrono::duration_cast<SteadyClock::duration>(
            std::chrono::duration<double>(fixed_delta_seconds));
    if (!io_context || !tls_context ||
        config.maximum_connections == 0 ||
        config.authentication_timeout <= std::chrono::milliseconds::zero() ||
        config.frame_timeout <= std::chrono::milliseconds::zero() ||
        config.snapshot_rate_hz > 240 ||
        config.player_rate_limit == 0 || config.maximum_tracked_player_rates == 0 ||
        config.player_rate_window <= std::chrono::milliseconds::zero() ||
        config.player_rate_window > std::chrono::minutes{1} ||
        config.maximum_outbound_frames == 0 || config.maximum_outbound_frames > 1024 ||
        !std::isfinite(config.movement_rate_capacity) ||
        config.movement_rate_capacity < 1.0 ||
        !std::isfinite(config.movement_rate_per_second) ||
        config.movement_rate_per_second <= 0.0 ||
        !std::isfinite(config.ip_rate_capacity) ||
        config.ip_rate_capacity < 1.0 ||
        !std::isfinite(config.ip_rate_per_second) ||
        config.ip_rate_per_second <= 0.0 ||
        config.maximum_tracked_ip_rates == 0 ||
        config.maximum_tracked_ip_rates > kMaximumTrackedIpAddresses ||
        config.maximum_queued_intents_per_player == 0 ||
        config.maximum_queued_intents_per_player >
            kMaximumQueuedIntentsPerPlayer ||
        tick_interval <= SteadyClock::duration::zero() ||
        config.evidence_log_path.empty() != config.evidence_checkpoint_path.empty() ||
        !config.on_error || !config.on_detection) {
        throw std::invalid_argument("network service configuration is invalid");
    }
    validate_movement_anomaly_config(config.movement_anomaly);
    return config;
}

std::shared_ptr<asio::ssl::context> configure_tls_context(
    std::shared_ptr<asio::ssl::context> context) {
    configure_tls(*context);
    return context;
}

void log_lifecycle(
    const NetworkServiceConfig& config,
    std::string_view event,
    const void* object) {
    static_cast<void>(object);
    write_json_log("info", "network_lifecycle", event);
    if (config.on_lifecycle) {
        config.on_lifecycle(event, object);
    }
}

}  // namespace

class NetworkService::Impl final
    : public std::enable_shared_from_this<NetworkService::Impl> {
public:
    class Connection final : public std::enable_shared_from_this<Connection> {
    public:
        Connection(
            std::shared_ptr<Impl> owner,
            Tcp::socket socket,
            std::string remote_ip);
        ~Connection();
        void start();
        void shutdown();
        void close();
        // Logs why the connection ended, then closes it.
        void close(std::string_view reason);
        [[nodiscard]] bool ready_for_snapshot() const noexcept;
        void send_snapshot(WorldSnapshot snapshot, std::uint64_t ack_sequence);
        void send_hit(std::uint64_t attacker, std::uint64_t victim,
                      std::uint16_t damage, Tick tick);
        void send_match_event(std::span<const std::uint8_t> payload);
        void send_enforcement(std::uint8_t action, std::uint16_t reason);
        void expect_match_spawn();
        [[nodiscard]] std::optional<std::uint64_t> player_id() const noexcept;
        [[nodiscard]] SessionError session_status(
            SteadyClock::time_point now) const;

    private:
        void arm_timeout(std::chrono::milliseconds timeout);
        void cancel_timeout();
        void read_credential();
        void read_header();
        void read_payload();
        void begin_tls_shutdown();
        bool observe_input(const InputDecodeResult& input, SteadyClock::time_point now);
        void send_pong(const std::uint8_t* timestamp);
        void send_reject(std::uint16_t reason);
        void close_with_observation(RuleSignal signal);
        void enqueue_outbound(net::Frame frame);
        void write_next();

        std::shared_ptr<Impl> owner_;
        asio::ssl::stream<Tcp::socket> stream_;
        std::string remote_ip_;
        asio::steady_timer timer_;
        SteadyClock::time_point timeout_expiry_{};
        std::array<std::uint8_t, kCredentialSize> credential_{};
        std::array<std::uint8_t, kMaximumInputFrameSize> frame_{};
        ProtocolHeader current_header_{};
        SequenceGuard sequence_guard_;
        TokenBucket limiter_;
        net::OutboundQueue outbound_;
        std::uint64_t outbound_sequence_{};
        bool reading_{};
        bool writing_{};
        bool kick_pending_{};
        std::optional<Tick> match_spawn_tick_;
        std::optional<MovementAnomalyDetector> movement_detector_;
        std::optional<InputTelemetry> input_telemetry_;
        std::string evidence_session_;
        std::optional<std::uint64_t> player_id_;
        bool authenticated_{};
        bool hello_received_{};
        bool handshake_in_progress_{};
        bool shutdown_requested_{};
        bool shutdown_started_{};
        bool closed_{};
    };

    Impl(
        std::shared_ptr<asio::io_context> io_context,
        std::shared_ptr<asio::ssl::context> tls_context,
        SessionStore& sessions,
        Simulation& simulation,
        NetworkServiceConfig config)
        : config_(validate_config(
              std::move(config),
              simulation.fixed_delta_seconds(),
              io_context,
              tls_context)),
          io_context_(std::move(io_context)),
          tls_context_(configure_tls_context(std::move(tls_context))),
          sessions_(sessions),
          simulation_(simulation),
          combat_(simulation_),
          detector_(config_.rule_detector),
          ip_rate_limiter_(
              config_.ip_rate_capacity,
              config_.ip_rate_per_second,
              config_.maximum_tracked_ip_rates),
          player_rate_limiter_(config_.player_rate_limit, config_.player_rate_window,
                               config_.maximum_tracked_player_rates),
          strand_(asio::make_strand(*io_context_)),
          acceptor_(strand_),
          tick_timer_(strand_),
          tick_interval_(std::chrono::duration_cast<SteadyClock::duration>(
              std::chrono::duration<double>(simulation.fixed_delta_seconds()))) {
        if (!config_.evidence_log_path.empty()) {
            evidence_.emplace(config_.evidence_log_path, config_.evidence_checkpoint_path);
        }
        emit_lifecycle("TLS context acquired", tls_context_.get());
    }

    ~Impl() {
        emit_lifecycle("TLS context released", tls_context_.get());
    }

    void emit_lifecycle(std::string_view event, const void* object) const {
        log_lifecycle(config_, event, object);
    }

    void start() {
        if (started_ || stop_requested_.load(std::memory_order_acquire)) {
            throw std::logic_error("network service can only be started once");
        }

        asio::error_code error;
        acceptor_.open(config_.endpoint.protocol(), error);
        if (error) {
            throw asio::system_error(error, "open network service acceptor");
        }
        acceptor_.set_option(Tcp::acceptor::reuse_address(true), error);
        if (error) {
            throw asio::system_error(error, "configure network service acceptor");
        }
        acceptor_.bind(config_.endpoint, error);
        if (error) {
            throw asio::system_error(error, "bind network service acceptor");
        }
        acceptor_.listen(asio::socket_base::max_listen_connections, error);
        if (error) {
            throw asio::system_error(error, "listen on network service acceptor");
        }

        started_ = true;
        next_tick_ = SteadyClock::now() + tick_interval_;
        next_snapshot_ = next_tick_;
        accept_next();
        tick();
    }

    void stop() {
        if (stop_requested_.exchange(true, std::memory_order_acq_rel)) {
            return;
        }
        const auto self = shared_from_this();
        asio::dispatch(strand_, [self] {
            if (self->stopping_) {
                return;
            }
            self->stopping_ = true;

            asio::error_code ignored;
            self->acceptor_.cancel(ignored);
            self->acceptor_.close(ignored);
            self->tick_timer_.cancel();

            const auto connections = self->connections_;
            for (const auto& connection : connections) {
                connection->shutdown();
            }
            self->intents_by_player_.clear();
        });
    }

    [[nodiscard]] Tcp::endpoint local_endpoint() const {
        asio::error_code error;
        const auto endpoint = acceptor_.local_endpoint(error);
        if (error) {
            throw asio::system_error(error, "read network service endpoint");
        }
        return endpoint;
    }

    [[nodiscard]] std::uint64_t slow_client_drops() const noexcept {
        return slow_client_drops_.load(std::memory_order_relaxed);
    }

    void record_tick(SteadyClock::duration work) noexcept {
        const auto micros = std::chrono::duration_cast<std::chrono::microseconds>(work).count();
        const auto bucket = std::min<std::size_t>(
            static_cast<std::size_t>(std::max<std::int64_t>(micros, 0)) / kTickBucketMicros,
            kTickBuckets - 1);
        tick_buckets_[bucket].fetch_add(1, std::memory_order_relaxed);
        if (work > tick_interval_) {
            tick_overruns_.fetch_add(1, std::memory_order_relaxed);
        }
    }

    [[nodiscard]] TickTiming tick_timing() const noexcept {
        std::array<std::uint64_t, kTickBuckets> counts{};
        TickTiming timing;
        for (std::size_t i = 0; i < kTickBuckets; ++i) {
            counts[i] = tick_buckets_[i].load(std::memory_order_relaxed);
            timing.ticks += counts[i];
        }
        timing.overruns = tick_overruns_.load(std::memory_order_relaxed);
        timing.dropped = dropped_ticks_.load(std::memory_order_relaxed);
        const auto percentile = [&](double fraction) {
            const auto rank = static_cast<std::uint64_t>(
                std::ceil(fraction * static_cast<double>(timing.ticks)));
            std::uint64_t seen = 0;
            for (std::size_t i = 0; i < kTickBuckets; ++i) {
                seen += counts[i];
                if (seen >= rank && seen != 0) {
                    return static_cast<double>((i + 1) * kTickBucketMicros) / 1000.0;
                }
            }
            return 0.0;
        };
        timing.p50_ms = percentile(0.50);
        timing.p95_ms = percentile(0.95);
        timing.p99_ms = percentile(0.99);
        return timing;
    }

private:
    friend class Connection;

    void accept_next() {
        if (stopping_) {
            return;
        }

        auto socket = std::make_shared<Tcp::socket>(strand_);
        const auto self = shared_from_this();
        acceptor_.async_accept(*socket, asio::bind_executor(
            strand_, [self, socket](const asio::error_code& error) {
                if (error) {
                    if (error != asio::error::operation_aborted &&
                        !self->stopping_) {
                        self->config_.on_error(error);
                        self->stop();
                    }
                    return;
                }

                if (self->connections_.size() >=
                    self->config_.maximum_connections) {
                    asio::error_code ignored;
                    socket->close(ignored);
                } else {
                    asio::error_code endpoint_error;
                    if (self->config_.snapshot_rate_hz != 0) {
                        socket->set_option(asio::socket_base::send_buffer_size(
                            kGameSendBufferBytes), endpoint_error);
                    }
                    const auto remote = endpoint_error ? Tcp::endpoint{}
                        : socket->remote_endpoint(endpoint_error);
                    std::string remote_ip;
                    if (!endpoint_error) {
                        remote_ip = remote.address().to_string();
                    }
                    if (endpoint_error) {
                        self->config_.on_error(endpoint_error);
                        asio::error_code ignored;
                        socket->close(ignored);
                    } else {
                        auto connection = std::make_shared<Connection>(
                            self, std::move(*socket), std::move(remote_ip));
                        self->connections_.insert(connection);
                        connection->start();
                    }
                }
                self->accept_next();
            }));
    }

    void tick() {
        if (stopping_) {
            return;
        }

        const auto self = shared_from_this();
        tick_timer_.expires_at(next_tick_);
        tick_timer_.async_wait(asio::bind_executor(
            strand_, [self](const asio::error_code& error) {
                if (error || self->stopping_) {
                    return;
                }

                std::vector<PlayerInput> inputs;
                std::vector<std::shared_ptr<Connection>> invalid_sessions;
                const auto now = SteadyClock::now();
                for (const auto& [player_id, weak_connection] :
                     self->active_players_) {
                    static_cast<void>(player_id);
                    if (const auto connection = weak_connection.lock()) {
                        const SessionError status = connection->session_status(now);
                        if (status == SessionError::crypto_failure) {
                            self->config_.on_error(service_error());
                            self->stop();
                            return;
                        }
                        if (status != SessionError::none) {
                            invalid_sessions.push_back(connection);
                        }
                    }
                }
                for (const auto& connection : invalid_sessions) {
                    connection->close();
                }

                inputs.reserve(self->intents_by_player_.size());
                for (auto& [player_id, intent_queue] :
                     self->intents_by_player_) {
                    inputs.push_back(PlayerInput{
                        player_id, intent_queue.advance_tick()});
                }
                const auto previous_phase = self->simulation_.match_phase();
                if (self->simulation_.step(inputs) != SimulationError::none) {
                    self->config_.on_error(service_error());
                    self->stop();
                    return;
                }

                self->publish_match_tick(previous_phase);
                self->publish_snapshots(now);
                self->record_tick(SteadyClock::now() - now);
                self->next_tick_ += self->tick_interval_;
                const auto tick_now = SteadyClock::now();
                // A late wake-up runs the missed ticks back to back so input queues,
                // which drain one intent per tick, keep pace with real time. Only a
                // stall longer than kMaximumTickLag drops simulation time.
                if (tick_now - self->next_tick_ > self->tick_interval_ * kMaximumTickLag) {
                    const auto behind = (tick_now - self->next_tick_) / self->tick_interval_;
                    self->dropped_ticks_.fetch_add(static_cast<std::uint64_t>(behind),
                        std::memory_order_relaxed);
                    self->next_tick_ = tick_now + self->tick_interval_;
                }
                self->tick();
            }));
    }

    std::optional<WorldPlayerState> replicated_player(std::uint64_t id) const {
        const auto player = simulation_.player(id);
        if (!player) {
            return std::nullopt;
        }
        const auto& current = intents_by_player_.at(id).current();
        return WorldPlayerState{id, wire_position(player->position.x),
            wire_position(player->position.y), current.yaw, player->health,
            player->health != 0, simulation_.spawn_protected(id)};
    }

    void publish_snapshots(SteadyClock::time_point now) {
        if (config_.snapshot_rate_hz == 0 || now < next_snapshot_) {
            return;
        }
        const auto interval = std::chrono::duration_cast<SteadyClock::duration>(
            std::chrono::duration<double>(1.0 / config_.snapshot_rate_hz));
        next_snapshot_ += interval;
        if (next_snapshot_ <= now) {
            next_snapshot_ = now + interval;
        }

        std::vector<std::shared_ptr<Connection>> recipients;
        std::array<WorldPlayerState, kMaximumWorldSnapshotPlayers> players{};
        std::size_t count = 0;
        for (const auto& [id, weak_connection] : active_players_) {
            const auto connection = weak_connection.lock();
            if (!connection || !connection->ready_for_snapshot()) {
                continue;
            }
            recipients.push_back(connection);
            if (count < players.size()) {
                if (const auto player = replicated_player(id)) {
                    players[count++] = *player;
                }
            }
        }
        const WorldSnapshot snapshot{simulation_.tick(), std::span(players).first(count)};
        for (const auto& recipient : recipients) {
            const auto id = *recipient->player_id();
            if (count == players.size() && id > players.back().id) {
                if (const auto player = replicated_player(id)) {
                    players.back() = *player;
                }
            }
            recipient->send_snapshot(snapshot, intents_by_player_.at(id).current().sequence);
        }
    }

    void publish_hit(std::uint64_t attacker, std::uint64_t victim, std::uint16_t damage) {
        const std::vector recipients(connections_.begin(), connections_.end());
        for (const auto& connection : recipients) {
            if (connection->ready_for_snapshot()) {
                connection->send_hit(attacker, victim, damage, simulation_.tick());
            }
        }
    }

    void publish_match_event(std::span<const std::uint8_t> payload) {
        const std::vector recipients(connections_.begin(), connections_.end());
        for (const auto& connection : recipients) {
            if (connection->ready_for_snapshot()) {
                connection->send_match_event(payload);
            }
        }
    }

    void publish_round_result() {
        publish_match_event(net::round_end_payload(
            simulation_.match_phase_tick(), simulation_.match_ranking()));
    }

    void publish_match_tick(MatchPhase previous) {
        const auto phase = simulation_.match_phase();
        if (previous != phase) {
            if (phase == MatchPhase::playing) {
                combat_.begin_round();
                for (const auto& connection : connections_) {
                    if (connection->ready_for_snapshot()) {
                        connection->expect_match_spawn();
                    }
                }
                publish_match_event(net::round_start_payload(simulation_.match_phase_tick()));
            } else if (phase == MatchPhase::intermission) {
                publish_round_result();
            }
        }
        for (const auto id : simulation_.match_respawned()) {
            const auto active = active_players_.find(id);
            const auto peer = active == active_players_.end() ? nullptr : active->second.lock();
            if (peer && peer->ready_for_snapshot()) {
                peer->expect_match_spawn();
                publish_match_event(net::life_payload(net::LifeEvent::respawn, id, simulation_.tick()));
            }
        }
    }

    void match_player_ready(Connection& connection, std::uint64_t id) {
        if (!simulation_.deathmatch_enabled()) {
            return;
        }
        simulation_.set_match_connected(id, true);
        if (simulation_.match_phase() == MatchPhase::playing) {
            connection.send_match_event(net::round_start_payload(simulation_.match_phase_tick()));
        } else if (simulation_.match_phase() == MatchPhase::intermission) {
            connection.send_match_event(net::round_end_payload(
                simulation_.match_phase_tick(), simulation_.match_ranking()));
        }
        if (const auto restriction = restricted_players_.find(id);
            restriction != restricted_players_.end()) {
            connection.send_enforcement(1, restriction->second);
        }
    }

    void register_player(
        const std::shared_ptr<Connection>& connection,
        std::uint64_t player_id,
        Vec2 movement) {
        if (active_players_.contains(player_id)) {
            connection->close();
            return;
        }
        active_players_.emplace(player_id, connection);
        intents_by_player_.try_emplace(
            player_id, config_.maximum_queued_intents_per_player);
        if (!enqueue_movement(player_id, movement)) {
            connection->close();
        }
    }

    [[nodiscard]] bool enqueue_movement(
        std::uint64_t player_id, Vec2 movement, std::uint64_t sequence = 0,
        std::uint16_t yaw = 0) {
        const auto queue = intents_by_player_.find(player_id);
        return queue != intents_by_player_.end() &&
               queue->second.enqueue(movement, sequence, yaw);
    }

    bool report_rule_signal(std::uint64_t player_id, RuleSignal signal,
                            std::string_view session, std::string_view detail = {}) {
        const auto result = detector_.observe(player_id, signal, simulation_.tick());
        if (result.error != RuleDetectorError::none) {
            config_.on_error(service_error());
            return false;
        }
        if (result.finding) {
            auto finding = *result.finding;
            if (evidence_) {
                const auto observations = "observations=" + std::to_string(finding.observations_in_window);
                const auto measurements = detail.empty() ? observations : observations + " " + std::string(detail);
                if (!evidence_->append({rule_signal_id(signal), finding.tick, session, measurements})) {
                    config_.on_error(service_error());
                    stop();
                    return false;
                }
            }
            if (simulation_.deathmatch_enabled() &&
                (finding.recommended_action == RecommendedAction::throttle ||
                 finding.recommended_action == RecommendedAction::disconnect)) {
                const auto active = active_players_.find(player_id);
                const auto peer = active == active_players_.end() ? nullptr : active->second.lock();
                if (peer && peer->ready_for_snapshot()) {
                    const auto reason = static_cast<std::uint16_t>(static_cast<unsigned>(signal) + 1U);
                    if (finding.recommended_action == RecommendedAction::disconnect) {
                        peer->send_enforcement(2, reason);
                        finding.applied_action = RecommendedAction::disconnect;
                        config_.on_detection(finding);
                        return false;
                    }
                    const auto [restriction, inserted] = restricted_players_.try_emplace(player_id, reason);
                    if (inserted) {
                        peer->send_enforcement(1, restriction->second);
                        finding.applied_action = RecommendedAction::throttle;
                    }
                }
            }
            config_.on_detection(finding);
        }
        return true;
    }

    void remove_connection(const std::shared_ptr<Connection>& connection) {
        connections_.erase(connection);
        const auto player_id = connection->player_id();
        if (!player_id) {
            return;
        }

        const auto active = active_players_.find(*player_id);
        if (active != active_players_.end() &&
            active->second.lock() == connection) {
            active_players_.erase(active);
            if (const auto queue = intents_by_player_.find(*player_id); queue != intents_by_player_.end()) {
                last_yaw_by_player_[*player_id] = queue->second.current().yaw;
                intents_by_player_.erase(queue);
            }
            simulation_.set_match_connected(*player_id, false);
        }
    }

    NetworkServiceConfig config_;
    std::shared_ptr<asio::io_context> io_context_;
    std::shared_ptr<asio::ssl::context> tls_context_;
    SessionStore& sessions_;
    Simulation& simulation_;
    Combat combat_;
    RuleDetector detector_;
    std::optional<EvidenceFileWriter> evidence_;
    IpRateLimiter ip_rate_limiter_;
    net::PlayerRateLimiter player_rate_limiter_;
    asio::strand<asio::io_context::executor_type> strand_;
    Tcp::acceptor acceptor_;
    asio::steady_timer tick_timer_;
    SteadyClock::duration tick_interval_;
    SteadyClock::time_point next_tick_{};
    SteadyClock::time_point next_snapshot_{};
    std::atomic_uint64_t slow_client_drops_{};
    // Upper bucket edge is reported, so percentiles round up to 50 us. The last
    // bucket also holds every tick slower than 50 ms.
    static constexpr std::size_t kTickBucketMicros = 50;
    static constexpr std::size_t kTickBuckets = 1000;
    std::array<std::atomic_uint64_t, kTickBuckets> tick_buckets_{};
    std::atomic_uint64_t tick_overruns_{};
    // 15 ticks is 0.25 s at 60 Hz.
    static constexpr int kMaximumTickLag = 15;
    std::atomic_uint64_t dropped_ticks_{};
    std::set<std::shared_ptr<Connection>> connections_;
    std::map<std::uint64_t, std::weak_ptr<Connection>> active_players_;
    std::map<std::uint64_t, IntentQueue> intents_by_player_;
    std::map<std::uint64_t, std::uint16_t> restricted_players_;
    // A reconnecting client keeps its aim, so its first input is judged against
    // the aim the server last held instead of 0. One entry per player ID seen.
    std::map<std::uint64_t, std::uint16_t> last_yaw_by_player_;
    bool started_{};
    bool stopping_{};
    std::atomic_bool stop_requested_{};
};

NetworkService::Impl::Connection::Connection(
    std::shared_ptr<Impl> owner, Tcp::socket socket, std::string remote_ip)
    : owner_(std::move(owner)),
      stream_(std::move(socket), *owner_->tls_context_),
      remote_ip_(std::move(remote_ip)),
      timer_(stream_.get_executor()),
      limiter_(
          owner_->config_.movement_rate_capacity,
          owner_->config_.movement_rate_per_second,
          SteadyClock::now()),
      outbound_(owner_->config_.maximum_outbound_frames) {
    owner_->emit_lifecycle("session created", this);
}

NetworkService::Impl::Connection::~Connection() {
    owner_->emit_lifecycle("session destroyed", this);
}

void NetworkService::Impl::Connection::start() {
    arm_timeout(owner_->config_.authentication_timeout);
    handshake_in_progress_ = true;
    owner_->emit_lifecycle("handshake started", this);
    const auto self = shared_from_this();
    stream_.async_handshake(
        asio::ssl::stream_base::server,
        asio::bind_executor(owner_->strand_,
            [self](const asio::error_code& error) {
                self->handshake_in_progress_ = false;
                self->cancel_timeout();
                self->owner_->emit_lifecycle(
                    error ? "handshake finished with error"
                          : "handshake finished",
                    self.get());
                if (error) {
                    self->close();
                    return;
                }
                self->read_credential();
            }));
}

void NetworkService::Impl::Connection::shutdown() {
    if (closed_ || shutdown_requested_) {
        return;
    }
    shutdown_requested_ = true;
    cancel_timeout();
    asio::error_code ignored;
    stream_.lowest_layer().cancel(ignored);
}

void NetworkService::Impl::Connection::close() {
    if (closed_) {
        return;
    }
    closed_ = true;
    cancel_timeout();
    asio::error_code ignored;
    stream_.lowest_layer().cancel(ignored);
    stream_.lowest_layer().shutdown(Tcp::socket::shutdown_both, ignored);
    stream_.lowest_layer().close(ignored);
    OPENSSL_cleanse(credential_.data(), credential_.size());
    owner_->remove_connection(shared_from_this());
}

void NetworkService::Impl::Connection::close(std::string_view reason) {
    if (!closed_) {
        owner_->emit_lifecycle(reason, this);
    }
    close();
}

void NetworkService::Impl::Connection::begin_tls_shutdown() {
    if (reading_ || writing_) {
        return;
    }
    if (closed_ || shutdown_started_ || handshake_in_progress_ ||
        !authenticated_) {
        if (!closed_ && !shutdown_started_) {
            close();
        }
        return;
    }
    shutdown_started_ = true;
    arm_timeout(std::chrono::milliseconds{250});
    owner_->emit_lifecycle("TLS shutdown started", this);
    const auto self = shared_from_this();
    stream_.async_shutdown(asio::bind_executor(
        owner_->strand_, [self](const asio::error_code& error) {
            self->cancel_timeout();
            self->owner_->emit_lifecycle(
                error ? "TLS shutdown finished with error"
                      : "TLS shutdown finished",
                self.get());
            self->close();
        }));
}

bool NetworkService::Impl::Connection::ready_for_snapshot() const noexcept {
    return hello_received_ && !shutdown_requested_ && !closed_ && !kick_pending_;
}

void NetworkService::Impl::Connection::send_snapshot(
    WorldSnapshot snapshot, std::uint64_t ack_sequence) {
    enqueue_outbound(net::encode_snapshot(snapshot, ++outbound_sequence_, ack_sequence));
}

bool NetworkService::Impl::Connection::observe_input(
    const InputDecodeResult& input, SteadyClock::time_point now) {
    const auto id = *player_id_;
    const auto player = owner_->simulation_.player(id);
    if (!player || !input_telemetry_) {
        close();
        return false;
    }
    const auto signal = input_telemetry_->observe(input, player->position,
        owner_->simulation_.world_bounds(), now);
    if (signal) {
        const auto details = "reported_x=" + std::to_string(input.movement.reported_position_x) +
            " reported_y=" + std::to_string(input.movement.reported_position_y) +
            " client_time_ms=" + std::to_string(input.client_time_ms);
        if (!owner_->report_rule_signal(id, *signal, evidence_session_, details)) {
            return false;
        }
    }
    // Aim is judged at the tick the client reports, like hit validation, so precision
    // and reaction time compare the client with what it saw rather than the present.
    const bool fired = (input.buttons & kFireButton) != 0;
    const auto geometry = owner_->simulation_.aim_geometry(id, input.movement.aim_angle_radians,
        input.tick_reference);
    const auto observations = input_telemetry_->observe_aim(geometry, fired, now);
    if (!observations.precision && !observations.trigger_timing) {
        return true;
    }
    const auto details = "target=" + std::to_string(geometry.target_id) +
        " signed_error=" + std::to_string(geometry.signed_error);
    if (observations.precision && !owner_->report_rule_signal(id,
            RuleSignal::aim_precision_anomaly, evidence_session_, details)) {
        return false;
    }
    return !observations.trigger_timing || owner_->report_rule_signal(id,
        RuleSignal::trigger_timing_anomaly, evidence_session_, details);
}

void NetworkService::Impl::Connection::send_hit(
    std::uint64_t attacker, std::uint64_t victim, std::uint16_t damage, Tick tick) {
    enqueue_outbound(net::encode_hit(attacker, victim, damage, tick, ++outbound_sequence_));
}

void NetworkService::Impl::Connection::expect_match_spawn() {
    const auto player = owner_->simulation_.player(*player_id_);
    if (movement_detector_ && player) {
        movement_detector_->expect_spawn(player->position);
        if (input_telemetry_) {
            input_telemetry_->expect_spawn();
        }
        match_spawn_tick_ = owner_->simulation_.tick();
    }
}

void NetworkService::Impl::Connection::send_match_event(std::span<const std::uint8_t> payload) {
    enqueue_outbound(net::encode_event(payload, ++outbound_sequence_));
}

void NetworkService::Impl::Connection::send_enforcement(std::uint8_t action, std::uint16_t reason) {
    const std::array<std::uint8_t, 4> payload{8, action,
        static_cast<std::uint8_t>(reason >> 8U), static_cast<std::uint8_t>(reason)};
    if (action == 2) {
        kick_pending_ = true;
        owner_->simulation_.set_match_connected(*player_id_, false);
        arm_timeout(owner_->config_.frame_timeout);
    }
    send_match_event(payload);
}

void NetworkService::Impl::Connection::send_pong(const std::uint8_t* timestamp) {
    enqueue_outbound(net::encode_pong(
        std::span<const std::uint8_t, 8>(timestamp, 8), ++outbound_sequence_));
}

void NetworkService::Impl::Connection::send_reject(std::uint16_t reason) {
    const std::array<std::uint8_t, 3> payload{7,
        static_cast<std::uint8_t>(reason >> 8U), static_cast<std::uint8_t>(reason)};
    enqueue_outbound(net::encode_event(payload, ++outbound_sequence_));
}

void NetworkService::Impl::Connection::close_with_observation(RuleSignal signal) {
    if (player_id_) {
        owner_->report_rule_signal(*player_id_, signal, evidence_session_);
    }
    if (!kick_pending_) {
        close();
    }
}

void NetworkService::Impl::Connection::enqueue_outbound(net::Frame frame) {
    const auto result = outbound_.push(std::move(frame));
    if (result == net::EnqueueResult::drop_slow_client) {
        owner_->slow_client_drops_.fetch_add(1, std::memory_order_relaxed);
        close("connection closed: outbound queue full");
    } else if (result == net::EnqueueResult::accepted && !writing_) {
        write_next();
    }
}

void NetworkService::Impl::Connection::write_next() {
    auto frame = outbound_.front();
    if (closed_) {
        return;
    }
    if (!frame) {
        if (kick_pending_) {
            close();
        }
        return;
    }
    writing_ = true;
    const auto self = shared_from_this();
    asio::async_write(stream_, asio::buffer(*frame), asio::bind_executor(
        owner_->strand_, [self, frame](const asio::error_code& error, std::size_t) {
            self->writing_ = false;
            if (self->closed_) {
                return;
            }
            if (self->shutdown_requested_) {
                self->begin_tls_shutdown();
            } else if (error) {
                self->close("connection closed: write failed");
            } else {
                self->outbound_.complete_write();
                self->write_next();
            }
        }));
}

std::optional<std::uint64_t>
NetworkService::Impl::Connection::player_id() const noexcept {
    return player_id_;
}

SessionError NetworkService::Impl::Connection::session_status(
    SteadyClock::time_point now) const {
    if (!player_id_) {
        return SessionError::invalid_credential;
    }
    const auto validation = owner_->sessions_.validate(credential_, now);
    if (validation.error != SessionError::none) {
        return validation.error;
    }
    return validation.player_id == *player_id_
        ? SessionError::none
        : SessionError::invalid_credential;
}

void NetworkService::Impl::Connection::arm_timeout(
    std::chrono::milliseconds timeout) {
    timer_.expires_after(timeout);
    timeout_expiry_ = SteadyClock::now() + timeout;
    const auto self = shared_from_this();
    timer_.async_wait(asio::bind_executor(
        owner_->strand_, [self, expiry = timeout_expiry_](const asio::error_code& error) {
            // An expired wait is already queued and cannot be cancelled, so a later
            // arm_timeout leaves it behind: ignore it rather than close a live peer.
            if (!error && expiry == self->timeout_expiry_) {
                if (self->shutdown_started_) {
                    asio::error_code ignored;
                    self->stream_.lowest_layer().cancel(ignored);
                } else {
                    self->close("connection closed: frame timeout");
                }
            }
        }));
}

void NetworkService::Impl::Connection::cancel_timeout() {
    timer_.cancel();
    timeout_expiry_ = {};
}

void NetworkService::Impl::Connection::read_credential() {
    arm_timeout(owner_->config_.authentication_timeout);
    const auto self = shared_from_this();
    asio::async_read(
        stream_, asio::buffer(credential_),
        asio::bind_executor(owner_->strand_,
            [self](const asio::error_code& error, std::size_t) {
                self->cancel_timeout();
                if (error) {
                    self->close();
                    return;
                }

                const auto validation = self->owner_->sessions_.validate(
                    self->credential_, SteadyClock::now());
                if (validation.error == SessionError::crypto_failure) {
                    self->owner_->config_.on_error(service_error());
                    self->close();
                    self->owner_->stop();
                    return;
                }
                const auto player =
                    self->owner_->simulation_.player(validation.player_id);
                if (validation.error != SessionError::none || !player) {
                    self->close();
                    return;
                }
                self->player_id_ = validation.player_id;
                const auto held = self->owner_->last_yaw_by_player_.find(validation.player_id);
                self->movement_detector_.emplace(
                    self->owner_->config_.movement_anomaly,
                    player->position,
                    SteadyClock::now(),
                    held == self->owner_->last_yaw_by_player_.end() ? 0.0
                        : held->second * (std::numbers::pi / 32768.0));
                self->input_telemetry_.emplace(self->owner_->config_.movement_anomaly);
                if (self->owner_->evidence_) {
                    self->evidence_session_ = opaque_evidence_session();
                    if (self->evidence_session_.empty()) {
                        self->owner_->config_.on_error(service_error());
                        self->close();
                        self->owner_->stop();
                        return;
                    }
                }
                self->authenticated_ = true;
                self->owner_->register_player(
                    self, validation.player_id, {});
                if (!self->closed_) {
                    self->read_header();
                }
            }));
}

void NetworkService::Impl::Connection::read_header() {
    if (closed_ || kick_pending_) {
        return;
    }
    arm_timeout(owner_->config_.frame_timeout);
    reading_ = true;
    const auto self = shared_from_this();
    asio::async_read(
        stream_, asio::buffer(frame_.data(), kProtocolHeaderSize),
        asio::bind_executor(owner_->strand_,
            [self](const asio::error_code& error, std::size_t) {
                self->reading_ = false;
                if (self->kick_pending_) {
                    return;
                }
                if (error || self->shutdown_requested_) {
                    self->cancel_timeout();
                    if (self->shutdown_requested_ && self->authenticated_) {
                        self->begin_tls_shutdown();
                    } else {
                        self->close("connection closed: read failed");
                    }
                    return;
                }

                const auto header = decode_protocol_header(
                    std::span<const std::uint8_t>(
                        self->frame_.data(), kProtocolHeaderSize));
                if (header.error != ProtocolError::none ||
                    (header.message_type > kInputMessageType &&
                     header.message_type != kPingMessageType) ||
                    (header.message_type == kHelloMessageType &&
                     self->hello_received_) ||
                    (header.message_type != kHelloMessageType &&
                     !self->hello_received_)) {
                    self->cancel_timeout();
                    self->close();
                    return;
                }
                self->current_header_ = header;
                self->read_payload();
            }));
}

void NetworkService::Impl::Connection::read_payload() {
    reading_ = true;
    const auto self = shared_from_this();
    const std::size_t payload_size = current_header_.payload_size;
    asio::async_read(
        stream_,
        asio::buffer(frame_.data() + kProtocolHeaderSize, payload_size),
        asio::bind_executor(owner_->strand_,
            [self](const asio::error_code& error, std::size_t) {
                self->reading_ = false;
                if (self->kick_pending_) {
                    return;
                }
                self->cancel_timeout();
                if (error || self->shutdown_requested_) {
                    if (self->shutdown_requested_ &&
                        self->authenticated_) {
                        self->begin_tls_shutdown();
                    } else {
                        self->close("connection closed: read failed");
                    }
                    return;
                }

                const std::size_t frame_size =
                    kProtocolHeaderSize + self->current_header_.payload_size;
                const std::span<const std::uint8_t> bytes(
                    self->frame_.data(), frame_size);
                if (self->current_header_.message_type == kHelloMessageType) {
                    if (decode_hello_frame(bytes).error != ProtocolError::none) {
                        self->close();
                        return;
                    }
                    self->hello_received_ = true;
                    self->owner_->match_player_ready(*self, *self->player_id_);
                    self->read_header();
                    return;
                }

                const bool ping = self->current_header_.message_type == kPingMessageType;
                std::optional<MoveFrame> movement;
                std::optional<InputDecodeResult> input;
                std::optional<FireFrame> fire;
                ProtocolError decode_error = ProtocolError::none;
                if (self->current_header_.message_type == kFireMessageType) {
                    const auto decoded = decode_fire_frame(bytes);
                    decode_error = decoded.error;
                    if (decode_error == ProtocolError::none) {
                        fire = decoded.frame;
                    }
                } else if (self->current_header_.message_type == kInputMessageType) {
                    const auto decoded = decode_input_frame(bytes);
                    decode_error = decoded.error;
                    if (decode_error == ProtocolError::none) {
                        input = decoded;
                        movement = decoded.movement;
                        if ((decoded.buttons & kFireButton) != 0) {
                            fire = FireFrame{decoded.movement.sequence,
                                decoded.movement.aim_angle_radians,
                                decoded.tick_reference};
                        }
                    }
                } else if (!ping) {
                    const auto decoded = decode_move_frame(bytes);
                    decode_error = decoded.error;
                    if (decode_error == ProtocolError::none) {
                        movement = decoded.frame;
                    }
                }
                if (decode_error != ProtocolError::none) {
                    const bool out_of_range =
                        decode_error == ProtocolError::invalid_movement;
                    if (out_of_range) {
                        self->close_with_observation(RuleSignal::movement_out_of_range);
                    } else {
                        self->close();
                    }
                    return;
                }
                const auto session_error = self->owner_->sessions_.validate(
                    self->credential_, SteadyClock::now()).error;
                if (session_error == SessionError::crypto_failure) {
                    self->owner_->config_.on_error(service_error());
                    self->close();
                    self->owner_->stop();
                    return;
                }
                if (session_error != SessionError::none) {
                    self->close();
                    return;
                }
                const ProtocolError sequence_error =
                    self->sequence_guard_.accept(
                        self->current_header_.sequence);
                if (sequence_error != ProtocolError::none) {
                    if (sequence_error == ProtocolError::replay_or_out_of_order) {
                        self->close_with_observation(RuleSignal::replayed_sequence);
                    } else {
                        self->close();
                    }
                    return;
                }
                const auto now = SteadyClock::now();
                if (!self->owner_->ip_rate_limiter_.consume(
                        self->remote_ip_, now)) {
                    self->close_with_observation(RuleSignal::ip_rate_exceeded);
                    return;
                }
                if (!self->limiter_.consume(now)) {
                    self->close_with_observation(RuleSignal::movement_rate_exceeded);
                    return;
                }

                if (!self->player_id_) {
                    self->close();
                    return;
                }
                const auto player_rate = self->owner_->player_rate_limiter_.consume(
                    *self->player_id_, now);
                if (player_rate != net::PlayerRateDecision::allowed) {
                    if (player_rate == net::PlayerRateDecision::invalid_player) {
                        self->close();
                        return;
                    }
                    if (!self->owner_->report_rule_signal(*self->player_id_,
                            RuleSignal::movement_rate_exceeded, self->evidence_session_)) {
                        return;
                    }
                    self->send_reject(kPlayerRateRejectReason);
                    self->read_header();
                    return;
                }

                if (input && !self->observe_input(*input, now)) {
                    return;
                }
                if (ping) {
                    self->send_pong(bytes.data() + kProtocolHeaderSize);
                }
                if (movement) {
                    if (!self->movement_detector_) {
                        const auto player_id = self->player_id_;
                        self->close();
                        if (player_id) {
                            self->owner_->config_.on_error(service_error());
                        }
                        return;
                    }
                    if (self->match_spawn_tick_ &&
                        static_cast<double>(self->owner_->simulation_.tick() - *self->match_spawn_tick_) *
                            self->owner_->simulation_.fixed_delta_seconds() > 0.5) {
                        self->movement_detector_->expire_spawn();
                        if (self->input_telemetry_) {
                            self->input_telemetry_->expire_spawn();
                        }
                        self->match_spawn_tick_.reset();
                    }
                    const MovementAnomaly anomaly =
                        self->movement_detector_->observe(
                            *movement, SteadyClock::now());
                    if (anomaly != MovementAnomaly::none) {
                        const auto signal = movement_rule_signal(anomaly);
                        if (signal) {
                            self->close_with_observation(*signal);
                        } else {
                            self->close();
                            self->owner_->config_.on_error(service_error());
                        }
                        return;
                    }

                    if (!self->owner_->enqueue_movement(
                            *self->player_id_,
                            Vec2{movement->x, movement->y}, movement->sequence,
                            static_cast<std::uint16_t>(std::lround(movement->aim_angle_radians *
                                (32768.0 / std::numbers::pi))))) {
                        self->close_with_observation(RuleSignal::movement_intent_queue_full);
                        return;
                    }
                }
                if (fire) {
                    const auto shooter = *self->player_id_;
                    const auto result = self->owner_->combat_.fire(FireIntent{
                        shooter, fire->aim_angle_radians, fire->tick_reference},
                        self->owner_->restricted_players_.contains(shooter));
                    if (result.rejection != FireRejection::none) {
                        self->send_reject(fire_reject_reason(result.rejection));
                    } else if (result.result.hit_player_id && result.result.applied_damage != 0) {
                        self->owner_->publish_hit(*self->player_id_, *result.result.hit_player_id,
                            static_cast<std::uint16_t>(result.result.applied_damage));
                        if (result.result.killed && self->owner_->simulation_.deathmatch_enabled()) {
                            const auto victim = *result.result.hit_player_id;
                            const auto tick = self->owner_->simulation_.tick();
                            self->owner_->publish_match_event(net::kill_payload(shooter, victim, tick));
                            self->owner_->publish_match_event(net::life_payload(net::LifeEvent::death, victim, tick));
                            if (self->owner_->simulation_.match_phase() == MatchPhase::intermission) {
                                self->owner_->publish_round_result();
                            }
                        }
                    }
                }
                self->read_header();
            }));
}

NetworkService::NetworkService(
    std::shared_ptr<asio::io_context> io_context,
    std::shared_ptr<asio::ssl::context> tls_context,
    SessionStore& sessions,
    Simulation& simulation,
    NetworkServiceConfig config)
    : impl_(std::make_shared<Impl>(
          std::move(io_context),
          std::move(tls_context),
          sessions,
          simulation,
          std::move(config))) {}

NetworkService::~NetworkService() {
    stop();
}

void NetworkService::start() {
    impl_->start();
}

void NetworkService::stop() {
    impl_->stop();
}

asio::ip::tcp::endpoint NetworkService::local_endpoint() const {
    return impl_->local_endpoint();
}

std::uint64_t NetworkService::slow_client_drops() const noexcept {
    return impl_->slow_client_drops();
}

TickTiming NetworkService::tick_timing() const noexcept {
    return impl_->tick_timing();
}

}  // namespace aegisguard
