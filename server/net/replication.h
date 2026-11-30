#pragma once

#include "../game/world_state.h"

#include <cstddef>
#include <cstdint>
#include <deque>
#include <memory>
#include <span>
#include <vector>

namespace aegisguard::net {

using Frame = std::vector<std::uint8_t>;

[[nodiscard]] Frame encode_snapshot(WorldSnapshot snapshot, std::uint64_t sequence,
                                    std::uint64_t ack_sequence);
[[nodiscard]] Frame encode_event(std::span<const std::uint8_t> payload, std::uint64_t sequence);
[[nodiscard]] Frame encode_hit(std::uint64_t attacker, std::uint64_t victim,
                               std::uint16_t damage, Tick tick, std::uint64_t sequence);
[[nodiscard]] Frame encode_pong(std::span<const std::uint8_t, 8> timestamp,
                                std::uint64_t sequence);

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
