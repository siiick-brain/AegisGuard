#include "aegisguard/protocol.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <limits>
#include <numbers>
#include <stdexcept>

namespace aegisguard {
namespace {

constexpr std::uint8_t kMagicFirst = 0x41;
constexpr std::uint8_t kMagicSecond = 0x47;
constexpr double kMovementScale = 1000.0;
constexpr double kPositionScale = 1000.0;
constexpr double kAngleScale = 2.0 * std::numbers::pi /
    static_cast<double>(std::numeric_limits<std::uint16_t>::max() + 1U);

std::uint16_t read_u16(const std::uint8_t* bytes) noexcept {
    return static_cast<std::uint16_t>(
        (static_cast<std::uint16_t>(bytes[0]) << 8U) |
        static_cast<std::uint16_t>(bytes[1]));
}

std::uint64_t read_u64(const std::uint8_t* bytes) noexcept {
    std::uint64_t value = 0;
    for (std::size_t index = 0; index < 8; ++index) {
        value = (value << 8U) | bytes[index];
    }
    return value;
}

std::uint32_t read_u32(const std::uint8_t* bytes) noexcept {
    return (static_cast<std::uint32_t>(bytes[0]) << 24U) |
           (static_cast<std::uint32_t>(bytes[1]) << 16U) |
           (static_cast<std::uint32_t>(bytes[2]) << 8U) |
           static_cast<std::uint32_t>(bytes[3]);
}

std::int32_t read_i16(const std::uint8_t* bytes) noexcept {
    const std::uint16_t raw = read_u16(bytes);
    if (raw <= static_cast<std::uint16_t>(std::numeric_limits<std::int16_t>::max())) {
        return raw;
    }
    return static_cast<std::int32_t>(raw) - 65536;
}

std::int64_t read_i32(const std::uint8_t* bytes) noexcept {
    const std::uint32_t raw = read_u32(bytes);
    if (raw <= static_cast<std::uint32_t>(
                   std::numeric_limits<std::int32_t>::max())) {
        return static_cast<std::int64_t>(raw);
    }
    return static_cast<std::int64_t>(raw) - 4294967296LL;
}

DecodeResult decode_movement_payload(
    const std::uint8_t* payload, std::uint64_t sequence) noexcept {
    const std::int32_t x = read_i16(payload);
    const std::int32_t y = read_i16(payload + 2);
    if (std::abs(x) > 1000 || std::abs(y) > 1000) {
        return {ProtocolError::invalid_movement, {}};
    }

    const auto angle = read_u16(payload + 4);
    const std::int64_t position_x = read_i32(payload + 6);
    const std::int64_t position_y = read_i32(payload + 10);
    return {ProtocolError::none,
        MoveFrame{
            sequence,
            static_cast<double>(x) / kMovementScale,
            static_cast<double>(y) / kMovementScale,
            static_cast<double>(angle) * kAngleScale,
            static_cast<double>(position_x) / kPositionScale,
            static_cast<double>(position_y) / kPositionScale}};
}

ProtocolError check_frame_size(std::size_t actual, std::size_t expected) noexcept {
    if (actual < expected) {
        return ProtocolError::incomplete_frame;
    }
    if (actual > expected) {
        return ProtocolError::trailing_bytes;
    }
    return ProtocolError::none;
}

bool valid_snapshot(std::span<const std::uint8_t> payload) noexcept {
    const auto count = payload[16];
    if (payload.size() != kSnapshotPrefixSize + count * kSnapshotPlayerSize) {
        return false;
    }
    for (std::size_t offset = kSnapshotPrefixSize; offset < payload.size();
         offset += kSnapshotPlayerSize) {
        if (read_u64(payload.data() + offset) == 0 ||
            (payload[offset + 22] & 0xfcU) != 0) {
            return false;
        }
    }
    return true;
}

bool valid_event(std::span<const std::uint8_t> payload) noexcept {
    const auto* data = payload.data();
    const auto size = payload.size();
    switch (payload[0]) {
    case 1:  // Hit
        return size == 27 && read_u64(data + 1) != 0 &&
            read_u64(data + 9) != 0 && read_u16(data + 17) != 0;
    case 2:  // Kill
        return size == 25 && read_u64(data + 1) != 0 && read_u64(data + 9) != 0;
    case 3:  // Death
    case 4:  // Respawn
        return size == 17 && read_u64(data + 1) != 0;
    case 5:  // Round start
        return size == 9;
    case 6: {  // Round end
        if (size < 10 || size != 10U + 10U * payload[9]) {
            return false;
        }
        for (std::size_t offset = 10; offset < size; offset += 10) {
            if (read_u64(data + offset) == 0) {
                return false;
            }
        }
        return true;
    }
    case 7:  // Reject
        return size == 3 && read_u16(data + 1) != 0;
    case 8:  // Enforcement notice
        return size == 4 && (payload[1] == 1 || payload[1] == 2) &&
            read_u16(data + 2) != 0;
    default:
        return false;
    }
}

}  // namespace

ProtocolHeader decode_protocol_header(
    std::span<const std::uint8_t> bytes) noexcept {
    if (bytes.size() < kProtocolHeaderSize) {
        return {ProtocolError::incomplete_header, 0, 0, 0};
    }
    if (bytes[0] != kMagicFirst || bytes[1] != kMagicSecond) {
        return {ProtocolError::invalid_magic, 0, 0, 0};
    }
    if (bytes[2] != kProtocolVersion) {
        return {ProtocolError::unsupported_version, 0, 0, 0};
    }
    const auto type = bytes[3];
    if (type > kPongMessageType) {
        return {ProtocolError::unknown_message_type, 0, 0, 0};
    }

    const auto payload_size = read_u16(bytes.data() + 4);
    const auto maximum = type <= kFireMessageType ? kMaximumPayloadSize
                                                 : kMaximumWirePayloadSize;
    if (payload_size > maximum) {
        return {ProtocolError::payload_too_large, 0, 0, 0};
    }
    bool valid_size = false;
    switch (type) {
    case kHelloMessageType: valid_size = payload_size == kHelloPayloadSize; break;
    case kMoveMessageType: valid_size = payload_size == kMovePayloadSize; break;
    case kFireMessageType: valid_size = payload_size == kFirePayloadSize; break;
    case kInputMessageType: valid_size = payload_size == kInputPayloadSize; break;
    case kSnapshotMessageType:
        valid_size = payload_size >= kSnapshotPrefixSize &&
            (payload_size - kSnapshotPrefixSize) % kSnapshotPlayerSize == 0;
        break;
    case kEventMessageType:
        valid_size = payload_size >= 3 && payload_size <= 170;
        break;
    case kPingMessageType:
    case kPongMessageType: valid_size = payload_size == 8; break;
    }
    if (!valid_size) {
        return {ProtocolError::invalid_payload_length, 0, 0, 0};
    }
    const std::uint64_t sequence = read_u64(bytes.data() + 6);
    if ((type == kHelloMessageType && sequence != 0) ||
        (type != kHelloMessageType && sequence == 0)) {
        return {ProtocolError::invalid_sequence, 0, 0, 0};
    }
    return {ProtocolError::none, bytes[3],
            static_cast<std::uint16_t>(payload_size), sequence};
}

HelloDecodeResult decode_hello_frame(
    std::span<const std::uint8_t> bytes) noexcept {
    const ProtocolHeader header = decode_protocol_header(bytes);
    if (header.error != ProtocolError::none) {
        return {header.error, {}};
    }
    if (header.message_type != kHelloMessageType) {
        return {ProtocolError::unknown_message_type, {}};
    }
    if (bytes.size() < kHelloFrameSize) {
        return {ProtocolError::incomplete_frame, {}};
    }
    if (bytes.size() > kHelloFrameSize) {
        return {ProtocolError::trailing_bytes, {}};
    }
    const std::uint16_t version = read_u16(bytes.data() + kProtocolHeaderSize);
    if (version != kProtocolVersion) {
        return {ProtocolError::unsupported_version, {}};
    }
    return {ProtocolError::none, HelloFrame{version}};
}

DecodeResult decode_move_frame(std::span<const std::uint8_t> bytes) noexcept {
    const ProtocolHeader header = decode_protocol_header(bytes);
    if (header.error != ProtocolError::none) {
        return {header.error, {}};
    }
    if (header.message_type != kMoveMessageType) {
        return {ProtocolError::unknown_message_type, {}};
    }
    if (bytes.size() < kMaximumFrameSize) {
        return {ProtocolError::incomplete_frame, {}};
    }
    if (bytes.size() > kMaximumFrameSize) {
        return {ProtocolError::trailing_bytes, {}};
    }

    return decode_movement_payload(bytes.data() + kProtocolHeaderSize, header.sequence);
}

FireDecodeResult decode_fire_frame(
    std::span<const std::uint8_t> bytes) noexcept {
    const ProtocolHeader header = decode_protocol_header(bytes);
    if (header.error != ProtocolError::none) {
        return {header.error, {}};
    }
    if (header.message_type != kFireMessageType) {
        return {ProtocolError::unknown_message_type, {}};
    }
    const std::size_t frame_size = kProtocolHeaderSize + kFirePayloadSize;
    if (bytes.size() < frame_size) {
        return {ProtocolError::incomplete_frame, {}};
    }
    if (bytes.size() > frame_size) {
        return {ProtocolError::trailing_bytes, {}};
    }

    return {
        ProtocolError::none,
        FireFrame{
            header.sequence,
            static_cast<double>(
                read_u16(bytes.data() + kProtocolHeaderSize)) * kAngleScale,
            read_u64(bytes.data() + kProtocolHeaderSize + 2)}};
}

InputDecodeResult decode_input_frame(
    std::span<const std::uint8_t> bytes) noexcept {
    const auto header = decode_protocol_header(bytes);
    if (header.error != ProtocolError::none) {
        return {header.error};
    }
    if (header.message_type != kInputMessageType) {
        return {ProtocolError::unknown_message_type};
    }
    const auto error = check_frame_size(bytes.size(), kMaximumInputFrameSize);
    if (error != ProtocolError::none) {
        return {error};
    }
    const auto* payload = bytes.data() + kProtocolHeaderSize;
    const auto buttons = payload[22];
    if ((buttons & ~kFireButton) != 0) {
        return {ProtocolError::invalid_payload};
    }
    const auto move = decode_movement_payload(payload, header.sequence);
    return {move.error, move.frame, read_u64(payload + 14),
            read_u64(payload + 23), buttons};
}

ProtocolError validate_wire_frame(std::span<const std::uint8_t> bytes) noexcept {
    const auto header = decode_protocol_header(bytes);
    if (header.error != ProtocolError::none) {
        return header.error;
    }
    const auto size_error = check_frame_size(
        bytes.size(), kProtocolHeaderSize + header.payload_size);
    if (size_error != ProtocolError::none) {
        return size_error;
    }
    const auto payload = bytes.subspan(kProtocolHeaderSize);
    switch (header.message_type) {
    case kHelloMessageType: return decode_hello_frame(bytes).error;
    case kMoveMessageType: return decode_move_frame(bytes).error;
    case kFireMessageType: return decode_fire_frame(bytes).error;
    case kInputMessageType: return decode_input_frame(bytes).error;
    case kSnapshotMessageType:
        return valid_snapshot(payload) ? ProtocolError::none
                                       : ProtocolError::invalid_payload;
    case kEventMessageType:
        return valid_event(payload) ? ProtocolError::none
                                    : ProtocolError::invalid_payload;
    default:
        return ProtocolError::none;
    }
}

ProtocolError SequenceGuard::accept(std::uint64_t sequence) noexcept {
    if (sequence == 0) {
        return ProtocolError::invalid_sequence;
    }
    if (sequence <= last_accepted_) {
        return ProtocolError::replay_or_out_of_order;
    }
    last_accepted_ = sequence;
    return ProtocolError::none;
}

std::uint64_t SequenceGuard::last_accepted() const noexcept {
    return last_accepted_;
}

TokenBucket::TokenBucket(double capacity, double tokens_per_second, Clock::time_point now)
    : capacity_(capacity),
      tokens_per_second_(tokens_per_second),
      tokens_(capacity),
      last_refill_(now) {
    if (!std::isfinite(capacity_) || capacity_ < 1.0 ||
        !std::isfinite(tokens_per_second_) || tokens_per_second_ <= 0.0) {
        throw std::invalid_argument("rate limit capacity and refill rate must be finite and positive");
    }
}

bool TokenBucket::consume(Clock::time_point now) {
    if (now < last_refill_) {
        return false;
    }

    const double elapsed = std::chrono::duration<double>(now - last_refill_).count();
    tokens_ = std::min(capacity_, tokens_ + elapsed * tokens_per_second_);
    last_refill_ = now;
    if (tokens_ < 1.0) {
        return false;
    }

    tokens_ -= 1.0;
    return true;
}

double TokenBucket::available_tokens() const noexcept {
    return tokens_;
}

}  // namespace aegisguard
