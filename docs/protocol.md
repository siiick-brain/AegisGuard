# Protocol and network service

## Status

The TLS 1.3 listener authenticates sessions, bounds frame parsing and applies
input on fixed simulation ticks. It publishes snapshots and uses separate
connection, address and player rate limits. Integration tests use loopback
sockets and ephemeral certificates. The listener defaults to loopback for
local development.

All listener callbacks and session validation run through one Asio strand.
Simulation ticks use the same strand. `SessionStore` protects its data with a
mutex. Callers must not access `Simulation` concurrently with a running
service. The referenced `io_context` and TLS context must remain alive.
The session store and simulation must remain alive as well. The error callback
must remain alive until service shutdown has completed.

## Version 4 game frames

The TLS connection carries one 32-byte session credential before the first
frame. The client sends exactly one HELLO before any input. Each frame starts
with the following 14-byte header. All multi-byte integers are big endian.
Signed integers use two's complement.

| Offset | Bytes | Field | Values |
|---:|---:|---|---|
| 0 | 2 | Magic | ASCII AG |
| 2 | 1 | Version | 4 |
| 3 | 1 | Type | 0 HELLO, 1 movement, 2 FIRE, 3 INPUT, 4 SNAPSHOT, 5 EVENT, 6 PING, 7 PONG |
| 4 | 2 | Payload size | Bytes after the header. Maximum 385 |
| 6 | 8 | Sequence | Zero for HELLO. Nonzero for every other frame |

On the client stream, sequence numbers increase strictly for every frame
following HELLO. There is no implicit downgrade. Server-originated frames use
their own sequence space. A full frame must have exactly the declared length.

### HELLO and INPUT

HELLO contains one unsigned 16-bit value equal to 4. The total size is 16 bytes.

INPUT carries movement and an optional fire intent. Its payload is 31 bytes.

| Payload offset | Bytes | Field | Values |
|---:|---:|---|---|
| 0 | 2 | move_x | Signed direction from -1000 to 1000 |
| 2 | 2 | move_y | Signed direction from -1000 to 1000 |
| 4 | 2 | yaw | Unsigned turn fraction. 65536 steps per revolution |
| 6 | 4 | claimed_x | Signed position in thousandths of a world unit |
| 10 | 4 | claimed_y | Signed position in thousandths of a world unit |
| 14 | 8 | tick_ref | Unsigned server tick reference for fire |
| 22 | 1 | buttons | Bit 0 is fire. Bits 1 through 7 are reserved and must be zero |
| 23 | 8 | client_time_ms | Unsigned client milliseconds for diagnostics |

The listener checks session ownership, rate and sequence before dispatching
INPUT. It derives movement from the normalized direction. Position and
client time never set server state. Fire uses the historical server tick and
server-owned player state. The listener supports version 4 movement and FIRE
frames for existing tooling. Movement uses the first 14 bytes of the INPUT
layout. FIRE carries yaw at offset 0 and tick_ref at offset 2 for a total of
10 payload bytes. The listener rejects version 3 and earlier.

### SNAPSHOT

SNAPSHOT is server-originated. It starts with unsigned server_tick and ack_seq
at offsets 0 and 8. Each is 8 bytes. Offset 16 contains a one-byte player count
from 0 through 16. Zero ack_seq means the server has applied no input for the
recipient. The payload length is exactly 17 plus 23 times the count.

The default snapshot rate is 20 Hz. Publication runs on simulation ticks,
so the effective rate cannot exceed the simulation tick rate. Each snapshot includes its recipient and
fills remaining slots with authenticated players who finished HELLO in ascending
player ID order. The acknowledgement advances after the authoritative tick
consumes the input. Each connection defaults to a 16-frame send queue and a
requested 4096-byte TCP send buffer. A full queue closes the slow connection and
increments the authenticated admin metric `aegisguard_slow_client_drops`.

| Player offset | Bytes | Field | Values |
|---:|---:|---|---|
| 0 | 8 | id | Nonzero unsigned player ID |
| 8 | 4 | x | Signed thousandths of a world unit |
| 12 | 4 | y | Signed thousandths of a world unit |
| 16 | 2 | yaw | Unsigned turn fraction |
| 18 | 4 | health | Unsigned server-owned health |
| 22 | 1 | flags | Bit 0 alive. Bit 1 spawn protected. Other bits zero |

### EVENT

EVENT is server-originated. Its payload starts with a one-byte kind followed
by the fields below in order. Player IDs must be nonzero.

| Kind | Name | Fields after kind | Payload bytes |
|---:|---|---|---:|
| 1 | hit | Attacker ID u64, victim ID u64, nonzero damage u16, tick u64 | 27 |
| 2 | kill | Killer ID u64, victim ID u64, tick u64 | 25 |
| 3 | death | Player ID u64, tick u64 | 17 |
| 4 | respawn | Player ID u64, tick u64 | 17 |
| 5 | round_start | Tick u64 | 9 |
| 6 | round_end | Tick u64, count u8 from 0 through 16, then count entries of player ID u64 and score u16 in ranking order | 10 plus 10 per entry |
| 7 | reject | Nonzero reason code u16 | 3 |
| 8 | enforcement_notice | Action u8 (1 restrict or 2 kick), nonzero reason code u16 | 4 |

The live REJECT codes are 1 for a per-player rate limit, 2 for a fire tick
outside the rewind window, 3 for fire cooldown and 4 for other invalid fire.

### PING and PONG

Each payload is one unsigned 64-bit timestamp in milliseconds. PING carries
the sender timestamp. PONG echoes it unchanged. The wire validator checks
size and sequence. The listener answers authenticated PING frames after HELLO.
The first snapshot can arrive independently of a PONG. Consumers dispatch
received frames by message type.

The shared vectors in [protocol-vectors.json](protocol-vectors.json) give
hex bytes and expected results. The C++ tests compile these fixtures from
the JSON source. Consumers should validate the exact payload size before
reading variable-length fields.

## Connection flow

1. The client completes a TLS handshake. The service context allows TLS 1.3
   only. Compression and renegotiation are disabled.
2. The client sends one 32-byte session credential inside the encrypted
   connection. Credentials must be issued through a trusted server-side path
   that is not part of this repository.
3. The service validates the credential and confirms that its player already
   exists in the simulation. Each player may have only one active connection.
4. The client sends a version 4 HELLO followed by INPUT or PING frames. The
   service revalidates the credential for every frame and simulation tick.
   Expiry or revocation closes the connection and removes its movement intent.
5. The service stores movement intents in a bounded FIFO for each connected
   player. The default queue holds 64 pending intents. Each simulation tick
   consumes one queued value and holds the last applied intent until the next
   value arrives. A full queue rejects the frame and closes the connection.
   Disconnecting removes that player's queue.

A local demo can provision 1 to 16 players beginning at `demo_player_id`.
The first credential uses `token_file` and additional credentials use
`token_file.<id>`. Multiplayer token files must be outside the repository.
The server creates them exclusively and removes this invocation's files if
demo provisioning fails.

Authentication and frame reads have separate deadlines. The TLS/authentication
deadline is three seconds. A complete frame has a one-second deadline. The default
connection cap is 128. Each connection has a token bucket with capacity 16 and
refill rate 60 frames per second. The shared per-IP bucket defaults to
capacity 128 and refill rate 120 frames per second. It tracks at most 4096
addresses and retains idle state for five minutes; reconnects from an address
reuse its existing bucket during that period. The per-player queue defaults
to 64 entries and is capped at 1024. Evaluate these initial values under
workload before deployment.

## Server-owned combat state

Players begin with 100 health. A valid FIRE intent applies 25 damage to the
nearest eligible player along the aim ray within 20 world units. The default
target radius is 0.5 world units. FIRE uses the current server tick or one of the previous 12 ticks by default.
The server rejects future or older references. Successful damage produces a HIT event
with the health actually removed. A rejected fire intent leaves health
unchanged. If an INPUT also carries valid movement, that movement can still
be applied independently. Eliminated players stop moving and respawn
with full health at their configured server-owned spawn position after 180
simulation ticks. These values are prototype defaults, not gameplay balance
results.

## Sequence and rate controls

`SequenceGuard` accepts strictly increasing values and rejects duplicates or
out-of-order input across movement and FIRE frames. It is scoped to one
authenticated connection. `TokenBucket` uses a monotonic clock and rejects
clock regression. Invalid framing and authentication close the connection
without returning protocol detail to the client. Replay and the connection or
IP rate guards also close the connection.

The per-player limiter defaults to 120 frames per 1000 ms and retains up to
1024 player rate records. Reconnecting within a window retains the same
allowance. A frame rejected by this limiter gets EVENT REJECT reason 1 and
consumes its inbound sequence. It does not advance the applied-input ACK. The
connection remains open unless a separate guard or the send queue closes it.

## Movement anomaly gates

Movement frames include client-reported position and aim telemetry. The
server compares position displacement against configured simulation speed
with a 250 ms latency grace and a 1.0-world-unit jitter allowance. A
displacement above 10 world units is classified as a teleport before the
speed check. Aim changes are compared using the shortest wrapped angular
distance; the default bound is 40 radians per second with a 20 ms grace.
These thresholds are engineering defaults, not empirical gameplay
calibration. Anomalous frames are rejected and the connection is closed.

The tests include deterministic latency, jitter and fast-turn examples. They
do not establish false-positive rates on real networks or validate a real
player population.

## Session credentials

`SessionStore` creates 256-bit credentials with OpenSSL's secure random
generator. It stores a SHA-256 digest rather than the reusable credential.
Each entry is bound to a server-supplied player ID. Credential lifetime ranges
from one second through one hour. The store supports revocation and caps the
number of stored sessions. Its default capacity is 4096. Expired entries are
removed during validation or before another credential is issued. Public operations are
mutex-protected.

The caller receives the plaintext credential once and must protect it.
`SessionStore` is mutex-protected. The network service uses it to validate
credentials during authentication and before each frame and simulation tick.
It does not implement a login flow or establish identity independently of the
server-supplied player ID.

## Transport decision and remaining work

The service uses TCP over TLS 1.3. Reliable ordered delivery fits the current
low-rate input protocol. It avoids a custom UDP reliability or congestion
layer. TCP head-of-line blocking may affect gameplay latency. Measure it before
considering another transport. Asio 1.36.0 uses Boost Software License 1.0.
OpenSSL 3.6.1 uses Apache License 2.0.

The server stops accepting and ticking before closing active connections. It
closes unauthenticated sockets immediately. It attempts TLS shutdown for
authenticated connections with a 250 ms deadline. The service sends no state
snapshots or acknowledgements to clients. The tests do not measure overload
capacity or connection churn. They do not measure latency percentiles or
long-run resource use.
