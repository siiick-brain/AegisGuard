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

## Two runs

Run 1 missed T2. Diagnosis on calibration seeds found two causes. The desync
check compared claims sent before a respawn with the new spawn point, which
also affects real clients (`fix: forgive in-flight claims after a respawn`).
The simulator replayed every missed tick back to back after its thread
stalled under host load, which no Godot client does
(`fix: cap bot catch-up after a stalled thread`). No detector threshold
changed. On calibration seeds 128 legitimate runs then raised no detection
and 8 of 8 obvious cheats were still flagged. Run 2 repeated the full
evaluation once with the same evaluation seeds.

Run 1 results are kept in `artifacts/eval-run1/`. Run 2 is the current result
in `artifacts/eval/` with `artifacts/logs/evaluation-run.log`.

## Results by threshold

| Threshold | Run 2 | Run 1 |
|---|---|---|
| T1 obvious cheats flagged within 5 s | Missed. Teleport 6 of 10. Speed, aim snap and flood 10 of 10 | Met, 10 of 10 each |
| T2 legitimate runs at restrict or above | Met. 0 of 208 | Missed. 13 of 208 |
| T2 legitimate runs kicked | Met. 0 of 208 | Met. 0 of 208 |
| T3 subtle cheats | Reported. Misses listed below | Reported |
| T4 one weak signal reaching disconnect | Met. 0 runs | Met. 0 runs |
| T5 tick p99 with 16 clients at 60 Hz | Met. 1.55 ms against 16.6 ms | Met. 3.75 ms |
| T6 headless round with 3 bots and matching scores | Met. 65.6 s, 0 mismatches | Met. 69.8 s, 0 mismatches |
| T7 correction p95 at 100 ms and 0 percent loss | Met. 0.083 world units against 0.25 | Met. 0.167 |
| T7 correction p95 at 100 ms and 2 percent loss | Met. 0.167 world units against 0.5 | Met. 0.167 |

## Cheat runs

| Cheat | Preset | Flagged within 5 s | Run 1 | Time to detect p50 / p95 (ms) | Highest action | Kicked runs |
|---|---|---:|---:|---|---|---:|
| aim_snap | moderate | 0 of 10 | 8 of 10 | not detected | none | 0 |
| aim_snap | obvious | 10 of 10 | 10 of 10 | 133 / 301 | disconnect | 5 |
| aim_snap | subtle | 0 of 10 | 6 of 10 | not detected | none | 0 |
| aimbot | moderate | 0 of 10 | 0 of 10 | not detected | none | 0 |
| aimbot | obvious | 0 of 10 | 0 of 10 | not detected | none | 0 |
| aimbot | subtle | 0 of 10 | 3 of 10 | not detected | none | 0 |
| clock_jump | moderate | 8 of 10 | 7 of 10 | 20 / 2662 | throttle | 0 |
| clock_jump | obvious | 6 of 10 | 6 of 10 | 17 / 1922 | throttle | 0 |
| clock_jump | subtle | 10 of 10 | 9 of 10 | 20 / 1443 | throttle | 0 |
| flood | moderate | 10 of 10 | 10 of 10 | 261 / 345 | disconnect | 10 |
| flood | obvious | 10 of 10 | 10 of 10 | 178 / 195 | disconnect | 10 |
| flood | subtle | 10 of 10 | 10 of 10 | 622 / 914 | disconnect | 9 |
| replay | moderate | 10 of 10 | 10 of 10 | 140 / 396 | disconnect | 8 |
| replay | obvious | 10 of 10 | 10 of 10 | 127 / 145 | disconnect | 10 |
| replay | subtle | 10 of 10 | 10 of 10 | 150 / 1070 | disconnect | 10 |
| speed | moderate | 10 of 10 | 10 of 10 | 1018 / 1088 | disconnect | 6 |
| speed | obvious | 10 of 10 | 10 of 10 | 568 / 593 | disconnect | 9 |
| speed | subtle | 10 of 10 | 10 of 10 | 2454 / 2631 | disconnect | 6 |
| teleport | moderate | 4 of 10 | 3 of 10 | 3464 / 4319 | disconnect | 2 |
| teleport | obvious | 6 of 10 | 10 of 10 | 1192 / 3154 | disconnect | 3 |
| teleport | subtle | 0 of 10 | 4 of 10 | not detected | none | 0 |
| triggerbot | moderate | 0 of 10 | 8 of 10 | not detected | none | 0 |
| triggerbot | obvious | 0 of 10 | 3 of 10 | not detected | none | 0 |
| triggerbot | subtle | 0 of 10 | 2 of 10 | not detected | none | 0 |
| wall_clip | moderate | 10 of 10 | 10 of 10 | 74 / 89 | throttle | 0 |
| wall_clip | obvious | 10 of 10 | 10 of 10 | 66 / 104 | throttle | 0 |
| wall_clip | subtle | 10 of 10 | 10 of 10 | 67 / 102 | throttle | 0 |

The run 1 column shows that the stalled-thread bursts had been adding
incidental detections. They inflated obvious teleport to 10 of 10 and gave
subtle aim snap, subtle aimbot and every triggerbot preset hits through
`movement_intent_queue_full` and `aim_snap_exceeded`. Without them those
cells fall to the detectors' real behaviour.

Obvious teleport is a T1 miss in run 2. A 0.83 unit jump is far below the
10 unit teleport threshold, so only accumulated jumps that push the claimed
position past the desync tolerance get caught. The thresholds were not
changed after this run.

The dedicated aim precision and trigger timing rules fired in none of the 270
cheat runs in either run. The precision rule needs a mean aim error within
0.002 radians of the server's current target position. A client-side aimbot
aims at snapshot positions that are about 50 ms old. Treat aimbot and
triggerbot as undetected in this build.

Missed in run 2 (T3): subtle teleport and subtle aim snap in every run,
moderate aim snap in every run, moderate teleport in 6 of 10, obvious clock
jump in 4 of 10 and every aimbot and triggerbot run.

## Legitimate runs

208 bots ran in 13 servers of 16 for 10 seconds each. Latency was drawn from
0 to 150 ms, jitter from 0 to 50 ms and loss from 0 to 2 percent per run.
None raised any detection in run 2. In run 1, 107 peaked at review and 13 at
throttle.

The ordinary bots paired with cheaters are not counted in T2. In run 2, 2 of
those 270 were flagged and 1 was disconnected. Flood and replay cheaters share
the 127.0.0.1 rate bucket with them.

Evidence completeness: the 11050 `rule_detection` lines in run 2 matched 11050
evidence log records.

## Scale

Each cohort ran 16, 32 or 64 ordinary bots for 20 seconds. Tick work is
measured from timer wake to snapshot publication in 50 microsecond buckets
and read from `/metrics`.

| Clients | Ticks sampled | Overruns | Tick work p50 (ms) | p95 (ms) | p99 (ms) | Run 1 p99 (ms) | Server CPU (s) | Server RSS (MB) |
|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| 16 | 1222 | 0 | 0.15 | 1.40 | 1.55 | 3.75 | 2.59 | 13.4 |
| 32 | 1206 | 0 | 0.25 | 2.35 | 2.60 | 9.10 | 4.11 | 13.4 |
| 64 | 1145 | 0 | 0.35 | 4.00 | 4.40 | 33.45 | 8.17 | 14.1 |

Run 2 held 60 Hz at 64 clients with no overruns. Run 1 overran 89 of 445
ticks at 64 clients because the bot bursts also loaded the shared CPU. The
Python clients still run on the same machine, which inflates every number.

## Client

T7 ran the Godot 4.7.2 client in `--smoke` mode through
`tools/cheatsim/netem.py`, which adds 100 ms in each direction (about 200 ms
round trip). Loss is modelled as a 200 ms retransmission stall on 2 percent
of TCP segments because the stream cannot drop bytes. Each run logged 200
snapshots. Median correction was 0.0 in both runs. The largest single
correction was 7.58 units at 0 percent loss and 7.83 at 2 percent, at the
first snapshots after the client started predicting.

T6 ran the client in `--match` mode with three hunting bots on a deathmatch
server. Player 9 reached 10 kills after 65.6 seconds. The client counted
player 9 at 10, player 10 at 9, player 8 at 1 and itself at 0, matching the
server's ROUND_END ranking for all four rows. The match raised no detections.

## Not covered

Real players, other machines and networks with packet reordering are not
covered. Fly cheats do not apply because the simulation is two dimensional.
