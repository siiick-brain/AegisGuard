#pragma once

#include "../game/world_state.h"

#include <cstddef>
#include <cstdint>
#include <deque>
#include <memory>
#include <span>
#include <vector>

namespace aegisguard {
struct MatchScore;
}

namespace aegisguard::net {

using Frame = std::vector<std::uint8_t>;

[[nodiscard]] Frame encode_snapshot(WorldSnapshot snapshot, std::uint64_t sequence,
                                    std::uint64_t ack_sequence);
[[nodiscard]] Frame encode_event(std::span<const std::uint8_t> payload, std::uint64_t sequence);
[[nodiscard]] Frame encode_hit(std::uint64_t attacker, std::uint64_t victim,
                               std::uint16_t damage, Tick tick, std::uint64_t sequence);
[[nodiscard]] Frame encode_pong(std::span<const std::uint8_t, 8> timestamp,
                                std::uint64_t sequence);
enum class LifeEvent : std::uint8_t { death = 3, respawn = 4 };

[[nodiscard]] Frame kill_payload(std::uint64_t killer, std::uint64_t victim, Tick tick);
[[nodiscard]] Frame life_payload(LifeEvent kind, std::uint64_t player, Tick tick);
[[nodiscard]] Frame round_start_payload(Tick tick);
[[nodiscard]] Frame round_end_payload(Tick tick, std::span<const MatchScore> ranking);

enum class EnqueueResult { accepted, drop_slow_client, closed };

class OutboundQueue {
public:
    explicit OutboundQueue(std::size_t capacity);

    [[nodiscard]] EnqueueResult push(Frame frame);
    [[nodiscard]] std::shared_ptr<const Frame> front() const;
    void complete_write();

private:
    std::size_t capacity_;
    bool closed_{};
    std::deque<std::shared_ptr<const Frame>> frames_;
};

}  // namespace aegisguard::net
