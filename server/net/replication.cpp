#include "replication.h"

#include "aegisguard/protocol.hpp"
#include "aegisguard/simulation.hpp"

#include <algorithm>
#include <stdexcept>
#include <utility>

namespace aegisguard::net {
namespace {

static_assert(kMaximumWorldSnapshotPlayers == kMaximumSnapshotPlayers);

void append_unsigned(Frame& frame, std::uint64_t value, std::size_t bytes) {
    for (auto remaining = bytes; remaining > 0; --remaining) {
        frame.push_back(static_cast<std::uint8_t>(value >> ((remaining - 1) * 8)));
    }
}

Frame header(std::uint8_t type, std::size_t payload_size, std::uint64_t sequence) {
    if (sequence == 0 || payload_size > kMaximumWirePayloadSize) {
        throw std::invalid_argument("invalid outbound frame header");
    }
    Frame frame{0x41, 0x47, kProtocolVersion, type};
    frame.reserve(kProtocolHeaderSize + payload_size);
    append_unsigned(frame, payload_size, 2);
    append_unsigned(frame, sequence, 8);
    return frame;
}

}  // namespace

Frame encode_snapshot(WorldSnapshot snapshot, std::uint64_t sequence,
                      std::uint64_t ack_sequence) {
    const auto count = std::min(snapshot.players.size(), kMaximumSnapshotPlayers);
    auto frame = header(kSnapshotMessageType,
        kSnapshotPrefixSize + kSnapshotPlayerSize * count, sequence);
    append_unsigned(frame, snapshot.server_tick, 8);
    append_unsigned(frame, ack_sequence, 8);
    append_unsigned(frame, count, 1);
    for (const auto& player : snapshot.players.first(count)) {
        append_unsigned(frame, player.id, 8);
        append_unsigned(frame, static_cast<std::uint32_t>(player.x_milliunits), 4);
        append_unsigned(frame, static_cast<std::uint32_t>(player.y_milliunits), 4);
        append_unsigned(frame, player.yaw_turn_fraction, 2);
        append_unsigned(frame, player.health, 4);
        append_unsigned(frame, (player.alive ? 1U : 0U) | (player.spawn_protected ? 2U : 0U), 1);
    }
    if (validate_wire_frame(frame) != ProtocolError::none) {
        throw std::invalid_argument("invalid world snapshot");
    }
    return frame;
}

Frame encode_event(std::span<const std::uint8_t> payload, std::uint64_t sequence) {
    auto frame = header(kEventMessageType, payload.size(), sequence);
    frame.insert(frame.end(), payload.begin(), payload.end());
    if (validate_wire_frame(frame) != ProtocolError::none) {
        throw std::invalid_argument("invalid event payload");
    }
    return frame;
}

Frame kill_payload(std::uint64_t killer, std::uint64_t victim, Tick tick) {
    Frame payload{2};
    append_unsigned(payload, killer, 8);
    append_unsigned(payload, victim, 8);
    append_unsigned(payload, tick, 8);
    return payload;
}

Frame life_payload(LifeEvent kind, std::uint64_t player, Tick tick) {
    Frame payload{static_cast<std::uint8_t>(kind)};
    append_unsigned(payload, player, 8);
    append_unsigned(payload, tick, 8);
    return payload;
}

Frame round_start_payload(Tick tick) {
    Frame payload{5};
    append_unsigned(payload, tick, 8);
    return payload;
}

Frame round_end_payload(Tick tick, std::span<const MatchScore> ranking) {
    if (ranking.size() > kMaximumSnapshotPlayers) {
        throw std::invalid_argument("round ranking exceeds the wire limit");
    }
    Frame payload{6};
    append_unsigned(payload, tick, 8);
    append_unsigned(payload, ranking.size(), 1);
    for (const auto& [id, kills] : ranking) {
        append_unsigned(payload, id, 8);
        append_unsigned(payload, kills, 2);
    }
    return payload;
}

Frame encode_hit(std::uint64_t attacker, std::uint64_t victim, std::uint16_t damage,
                 Tick tick, std::uint64_t sequence) {
    if (attacker == 0 || victim == 0 || damage == 0) {
        throw std::invalid_argument("invalid hit event");
    }
    auto frame = header(kEventMessageType, 27, sequence);
    append_unsigned(frame, 1, 1);
    append_unsigned(frame, attacker, 8);
    append_unsigned(frame, victim, 8);
    append_unsigned(frame, damage, 2);
    append_unsigned(frame, tick, 8);
    return frame;
}

Frame encode_pong(std::span<const std::uint8_t, 8> timestamp, std::uint64_t sequence) {
    auto frame = header(kPongMessageType, timestamp.size(), sequence);
    frame.insert(frame.end(), timestamp.begin(), timestamp.end());
    return frame;
}

OutboundQueue::OutboundQueue(std::size_t capacity) : capacity_(capacity) {
    if (capacity == 0) {
        throw std::invalid_argument("outbound queue requires positive capacity");
    }
}

EnqueueResult OutboundQueue::push(Frame frame) {
    if (closed_) {
        return EnqueueResult::closed;
    }
    if (frame.size() > kProtocolHeaderSize + kMaximumWirePayloadSize) {
        throw std::invalid_argument("outbound frame exceeds the wire limit");
    }
    if (frames_.size() == capacity_) {
        closed_ = true;
        frames_.clear();
        return EnqueueResult::drop_slow_client;
    }
    frames_.push_back(std::make_shared<const Frame>(std::move(frame)));
    return EnqueueResult::accepted;
}

std::shared_ptr<const Frame> OutboundQueue::front() const {
    return frames_.empty() ? nullptr : frames_.front();
}

void OutboundQueue::complete_write() {
    if (!frames_.empty()) {
        frames_.pop_front();
    }
}

}  // namespace aegisguard::net
