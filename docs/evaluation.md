# Evaluation

These are lab results from a protocol-level simulator on one Windows machine.
They are not real-player accuracy. Every client, bot and cheater shared the
CPU with the server and connected from 127.0.0.1.

## How the numbers were produced

`scripts/run-evaluation.ps1` runs `tools/evaluate_sim.py`. Each cohort starts a
fresh server with throwaway certificates and demo tokens in a temporary
directory, then drives live TLS 1.3 sessions from `tools/cheatsim/live.py`. The
server logs every finding as a `rule_detection` line with player, tick and
recommended action. The evaluator joins those lines to the simulator labels by
player. A detection with no label counts as an unlabelled false positive.

All seeds come from the evaluation row of `docs/evaluation-seeds.md`, which has
not changed since it was committed. Flag means the recommended action reached
review. Restrict means throttle. Kick means disconnect. The server has no ban
action, so T2 and T4 treat disconnect as the strongest outcome.

The cheat runs pair one cheater with one ordinary bot so aim cheats have a
target. Each run lasts 6 seconds and the cheat starts after 1 second. There
are 10 runs per cheat and preset, one per evaluation seed. The obvious presets
follow T1: speed factor 2.0, a jump of 0.83 world units (ten times the 5/60
unit one-tick displacement), a 120 degree snap and five times the 60 per
second movement rate.

## Six runs

Every fix below was found and checked on the calibration seeds or in a
controlled replay. Each evaluation run then measured the evaluation seeds
once. No detector threshold was changed to match a result.

| Run | Code under test | Outcome |
|---|---|---|
| 1 | Merged wave two | T2 missed. 13 of 208 legitimate runs restricted |
| 2 | Respawn desync grace and a bot catch-up cap | T2 met. Obvious teleport fell to 6 of 10, a T1 miss |
| 3 | Desync judged against the authoritative track | T1 and T2 met |
| 4 | Aim kept across reconnects and bots clear state on reconnect | T1 and T2 met. 11 legitimate runs reached review on a busy host |
| 5 | The tick loop catches up missed ticks | T1 and T2 met. No legitimate run raised any detection |
| 6 | Aim judged at the reported tick, a count-based precision rule and realistic aim cheats | T1 and T2 met. Every aimbot run detected. This is the current result |

The run 1 false positives had two causes. The desync check compared claims
sent before a respawn with the new spawn point. The simulator also replayed
every missed tick at once after its thread stalled. Fixing those removed
bursts that had also been producing incidental detections, which is why run 2
lost obvious teleport. Run 3 replaced the desync tolerance of about 2.3 world
units, which assumed the claim could be up to 0.25 s stale, with a check
against the last 64 authoritative positions at 0.5 units. An honest client
claims a position the server held, so lag no longer counts as drift. Run 4
followed a T6 match where bots looped through reconnects. The server forgot
each player's aim on disconnect and judged the next first input against 0
radians. Run 5 followed the load experiment below. Run 6 followed the aim
investigation below.

Run outputs: `artifacts/eval-run1/` through `artifacts/eval-run6/`, with the
current copy in `artifacts/eval/` and its log in
`artifacts/logs/evaluation-run.log`.

## Load sensitivity

Runs 1 and 4 showed that results moved with host load. `tools/load_replay.py`
isolates where. It replays one fixed schedule of 600 inputs (10 s at 60 Hz)
against a fresh server, three times idle and three times with one busy
process per core. Only the claimed position comes from live snapshots. For
each run it records how late each input was sent, the tick that applied it,
the position after it and every detection.

| | Idle, 3 runs | Loaded before the fix, 3 runs | Loaded after the fix, 3 runs |
|---|---|---|---|
| Inputs accepted | 600 each | 114 to 119, then disconnected | 600 each |
| Server ticks | 626 to 649 | 65 to 67 | 626 to 641 |
| Latest input send | 16 to 18 ms | 12 to 16 ms | 16 ms |
| Detections | none | `movement_intent_queue_full` at tick 57 to 61 | none |

Delivery barely changed and detection behaved correctly. The divergence
started in the simulation clock. When a tick woke late, the loop skipped to
the next interval and dropped the missed ticks. Under load the server ran at
about half rate while inputs arrived at full rate, so the 64-intent queue
filled and disconnected an honest player. Tick work stayed small, so the
overrun metric read 0 throughout. The loop now runs missed ticks back to back
and drops time only after a stall longer than 15 ticks, counted in
`aegisguard_ticks_dropped`. After the fix a few inputs still landed one or two
ticks apart from the idle runs, but no run raised a detection. Outputs:
`artifacts/load-replay-before/` and `artifacts/load-replay-after/`.

## Aim cheats

Through run 5 the aim precision and trigger timing rules fired in none of the
270 cheat runs. On calibration seeds the simulated obvious aimbot hit 7
percent of its shots against 20 percent for an honest bot, so it was not a
working aimbot. Four causes were found and fixed before run 6.

- The server judges a hit at the tick the client reports, but measured aim
  precision against current positions. Fired inputs now measure aim at the
  same rewound tick.
- The bots reported a tick six ticks older than the snapshot they aimed at.
  They now report that snapshot's tick, which is what a client relying on lag
  compensation must do.
- The bots fired at targets up to 25 units away, beyond the 20 unit weapon
  range. The aim cheaters also never closed on anyone. Bots now fire only in
  range and aim cheaters move toward the nearest opponent.
- One shot with no target in reach reset the 8-shot precision window. One
  stray shot also broke its mean test. The rule now ignores shots with no target
  and flags a window when at least 6 of 8 shots land within 1 mrad.

Aim cheat runs last 30 s instead of 6 s. A flag needs two precision windows,
about 16 near-perfect shots. Every kill also leaves the target dead for 3 s.
On calibration seeds the obvious aimbot was flagged in 5 of 5 runs and 128
honest bots raised no detection.

In run 6 every aimbot run was detected, between 9.7 and 25.3 s after the cheat
started. The precision rule fired in 9 of 10 obvious runs and in none of the
subtle or moderate runs, whose added aim noise of 0.03 and 0.01 radians is far
above 1 mrad. Those were caught by `aim_snap_exceeded`, because the aimbot
turns instantly to each new target. The triggerbot was not detected at any
strength. Its rule needs 8 fast and consistent reactions. It takes one
reaction sample per new target, which a 30 s fight does not supply. The few
aimbot and triggerbot detections in run 1 came from the input bursts that run
2 removed.

## Results by threshold

| Threshold | Run 6 | Runs 1 / 2 / 3 / 4 / 5 |
|---|---|---|
| T1 obvious cheats flagged within 5 s | Met. Speed, teleport, aim snap and flood 10 of 10 each | Met / missed (teleport 6) / met / met / met |
| T2 legitimate runs at restrict or above | Met. 0 of 208 | 13 / 0 / 0 / 0 / 0 |
| T2 legitimate runs kicked | Met. 0 of 208 | 0 / 0 / 0 / 0 / 0 |
| T3 subtle cheats | Reported. Misses listed below | Reported |
| T4 one weak signal reaching disconnect | Met. 0 runs | 0 / 0 / 0 / 0 / 0 |
| T5 tick p99 with 16 clients at 60 Hz | Met. 1.50 ms against 16.6 ms | 3.75 / 1.55 / 1.80 / 3.95 / 2.10 ms |
| T6 headless round with 3 bots and matching scores | Met. 65.2 s, 0 mismatches | Met in each recorded run |
| T7 correction p95 at 100 ms and 0 percent loss | Met. 0.088 world units against 0.25 | 0.167 / 0.083 / 0.167 / 0.084 / 0.088 |
| T7 correction p95 at 100 ms and 2 percent loss | Met. 0.167 world units against 0.5 | 0.167 in every run |

## Cheat runs

| Cheat | Preset | Run 6 detected | Within 5 s | Runs 1 / 2 / 3 / 4 / 5 detected | Time to detect p50 / p95 (ms) | Highest action | Kicked |
|---|---|---:|---:|---|---|---|---:|
| aim_snap | moderate | 0 of 10 | 0 | 8 / 0 / 1 / 0 / 0 | not detected | observe | 0 |
| aim_snap | obvious | 10 of 10 | 10 | 10 / 10 / 10 / 10 / 10 | 105 / 286 | throttle | 0 |
| aim_snap | subtle | 0 of 10 | 0 | 6 / 0 / 0 / 0 / 0 | not detected | none | 0 |
| aimbot | moderate | 10 of 10 | 0 | 0 / 0 / 0 / 0 / 0 | 13226 / 13419 | throttle | 0 |
| aimbot | obvious | 10 of 10 | 0 | 0 / 0 / 0 / 0 / 0 | 13258 / 13507 | throttle | 0 |
| aimbot | subtle | 10 of 10 | 0 | 3 / 0 / 0 / 0 / 0 | 13326 / 21315 | throttle | 0 |
| clock_jump | moderate | 6 of 10 | 6 | 7 / 8 / 8 / 8 / 9 | 544 / 2976 | throttle | 0 |
| clock_jump | obvious | 4 of 10 | 4 | 6 / 6 / 6 / 5 / 5 | 20 / 542 | throttle | 0 |
| clock_jump | subtle | 8 of 10 | 8 | 9 / 10 / 7 / 8 / 8 | 22 / 1614 | throttle | 0 |
| flood | moderate | 10 of 10 | 10 | 10 / 10 / 10 / 10 / 10 | 318 / 335 | throttle | 0 |
| flood | obvious | 10 of 10 | 10 | 10 / 10 / 10 / 10 / 10 | 188 / 205 | disconnect | 10 |
| flood | subtle | 10 of 10 | 10 | 10 / 10 / 10 / 10 / 10 | 969 / 1137 | throttle | 0 |
| out_of_bounds | moderate | 10 of 10 | 10 | 10 / 10 / 10 / 10 / 10 | 101 / 118 | throttle | 0 |
| out_of_bounds | obvious | 10 of 10 | 10 | 10 / 10 / 10 / 10 / 10 | 98 / 108 | throttle | 0 |
| out_of_bounds | subtle | 10 of 10 | 10 | 10 / 10 / 10 / 10 / 10 | 103 / 135 | throttle | 0 |
| replay | moderate | 10 of 10 | 10 | 10 / 10 / 10 / 10 / 10 | 408 / 418 | throttle | 0 |
| replay | obvious | 10 of 10 | 10 | 10 / 10 / 10 / 10 / 10 | 153 / 163 | throttle | 0 |
| replay | subtle | 10 of 10 | 10 | 10 / 10 / 10 / 10 / 10 | 1082 / 1091 | review | 0 |
| speed | moderate | 10 of 10 | 10 | 10 / 10 / 10 / 10 / 10 | 348 / 372 | disconnect | 6 |
| speed | obvious | 10 of 10 | 10 | 10 / 10 / 10 / 10 / 10 | 182 / 191 | disconnect | 9 |
| speed | subtle | 10 of 10 | 10 | 10 / 10 / 10 / 10 / 10 | 736 / 748 | disconnect | 6 |
| teleport | moderate | 10 of 10 | 10 | 3 / 4 / 10 / 10 / 10 | 613 / 2496 | disconnect | 1 |
| teleport | obvious | 10 of 10 | 10 | 10 / 6 / 10 / 10 / 10 | 86 / 2273 | disconnect | 2 |
| teleport | subtle | 7 of 10 | 7 | 4 / 0 / 7 / 6 / 6 | 2214 / 3627 | throttle | 0 |
| triggerbot | moderate | 0 of 10 | 0 | 8 / 0 / 0 / 0 / 0 | not detected | none | 0 |
| triggerbot | obvious | 0 of 10 | 0 | 3 / 0 / 0 / 0 / 0 | not detected | none | 0 |
| triggerbot | subtle | 0 of 10 | 0 | 2 / 0 / 0 / 0 / 0 | not detected | none | 0 |

`out_of_bounds` was recorded as `wall_clip` before run 5. The arena has no
internal walls, so the cheat claims positions outside the world bounds.

Kicks fell from run 4 onward for moderate and subtle flood, every replay
preset and obvious aim snap. Disconnect needs six observations of one rule
plus two of another. The reconnect aim bug had been adding aim snap
observations to every cheater that got disconnected, which supplied that
second rule.

Missed in run 6 (T3): every triggerbot run, subtle and moderate aim snap in
every run, subtle teleport in 3 of 10, obvious clock jump in 6 of 10, moderate
clock jump in 4 of 10 and subtle clock jump in 2 of 10. Aimbots were detected
in every run but never within 5 s.

## Legitimate runs

208 bots ran in 13 servers of 16 for 10 seconds each. Latency was drawn from
0 to 150 ms, jitter from 0 to 50 ms and loss from 0 to 2 percent per run.
In run 6 none raised any detection. The ordinary bots paired with cheaters
are not counted in T2. None of those 270 were flagged either.

Evidence completeness: the 9479 `rule_detection` lines in run 6 matched 9479
evidence log records.

## Scale

Each cohort ran 16, 32 or 64 ordinary bots for 20 seconds. Tick work is
measured from timer wake to snapshot publication in 50 microsecond buckets
and read from `/metrics`.

| Clients | Run 6 p50 (ms) | p95 (ms) | p99 (ms) | Overruns | Ticks | Runs 1 / 2 / 3 / 4 / 5 p99 (ms) |
|---:|---:|---:|---:|---:|---:|---|
| 16 | 0.15 | 1.40 | 1.50 | 0 | 1227 | 3.75 / 1.55 / 1.80 / 3.95 / 2.10 |
| 32 | 0.25 | 2.35 | 2.60 | 0 | 1223 | 9.10 / 2.60 / 2.95 / 9.60 / 5.10 |
| 64 | 0.35 | 4.00 | 4.60 | 0 | 1210 | 33.45 / 4.40 / 5.10 / 16.70 / 8.40 |

Run 6 held 60 Hz at 64 clients with no overruns and 1210 ticks in the
window. Run 4 completed 893 ticks with 9 overruns at 64 clients. The Python
clients run on the same machine, which inflates every number here.

## Client

T7 ran the Godot 4.7.2 client in `--smoke` mode through
`tools/cheatsim/netem.py`, which adds 100 ms in each direction (about 200 ms
round trip). Loss is modelled as a 200 ms retransmission stall on 2 percent
of TCP segments because the stream cannot drop bytes. Each run logged 200
snapshots and the median correction was 0.0. The largest corrections occur at
the first snapshots after the client starts predicting.

T6 ran the client in `--match` mode with three hunting bots on a deathmatch
server. In run 6 the round ended after 65.2 seconds and the client matched
the server's ROUND_END ranking for all four players. Before the harness
started the client ahead of the bots, 20 of 25 repeated matches passed. Two
failures were score mismatches. The logged one came from a kill before the
headless client joined. The other three were client stalls whose output was
lost, which the harness now keeps. After the change 13 of 13 passed. A player
who joins mid-round only counts kills it saw. The ROUND_END ranking is the
authoritative score.

## Not covered

Real players, other machines and networks with packet reordering are not
covered. Fly cheats do not apply because the simulation is two dimensional.
The honest bot's aim is a model, so the precision rule has not been checked
against real human aim.
