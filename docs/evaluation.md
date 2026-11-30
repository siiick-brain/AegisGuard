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
not changed since it was committed. The detectors were not changed after the
evaluation run. Two server bugs were fixed before it, both found with
calibration seeds: a respawn outside deathmatch was not reported to the
movement checks (`fix: rebase movement checks after any respawn`). The admin
listener also refused TLS session resumption. ZAP found that after the
detector run and it is unrelated to detection.

Flag means the recommended action reached review. Restrict means throttle.
Kick means disconnect. The server has no ban action, so T2 and T4 treat
disconnect as the strongest outcome.

The cheat runs pair one cheater with one ordinary bot so aim cheats have a
target. Each run lasts 6 seconds and the cheat starts after 1 second. There
are 10 runs per cheat and preset, one per evaluation seed. The obvious presets
follow T1: speed factor 2.0, a jump of 0.83 world units (ten times the 5/60
unit one-tick displacement), a 120 degree snap and five times the 60 per
second movement rate.

Raw output: `artifacts/eval/results.json`, `artifacts/eval/results.csv`,
`artifacts/eval/runs.jsonl`, `artifacts/eval/client.json`,
`artifacts/eval/detection-rates.svg` and `artifacts/logs/evaluation-run.log`.

## Results by threshold

| Threshold | Result | Evidence |
|---|---|---|
| T1 obvious cheats flagged within 5 s | Met. Speed, teleport, aim snap and flood each 10 of 10 | Cheat table below |
| T2 legitimate runs at restrict or above | Missed. 13 of 208 runs (6.25 percent) against a limit of 1 percent | Legitimate runs section |
| T2 legitimate runs kicked or banned | Met. 0 of 208 | Legitimate runs section |
| T3 subtle cheats | Reported. Misses listed below | Cheat table below |
| T4 one weak signal reaching the strongest action | Met. 0 runs reached disconnect with a single rule | `single_signal_kicks` in results.json |
| T5 tick p99 with 16 clients at 60 Hz | Met. 3.75 ms against 16.6 ms | Scale table below |
| T6 headless round with 3 bots and matching scores | Met. Round ended after 69.8 s with 0 score mismatches | Client section |
| T7 correction p95 at 100 ms and 0 percent loss | Met. 0.167 world units against 0.25 | Client section |
| T7 correction p95 at 100 ms and 2 percent loss | Met. 0.167 world units against 0.5 | Client section |

## Cheat runs

| Cheat | Preset | Runs | Flagged within 5 s | Detection rate | Time to detect p50 / p95 (ms) | Highest action | Kicked runs |
|---|---|---:|---:|---:|---|---|---:|
| aim_snap | moderate | 10 | 8 | 0.8 | 2370 / 3913 | throttle | 0 |
| aim_snap | obvious | 10 | 10 | 1.0 | 65 / 517 | disconnect | 3 |
| aim_snap | subtle | 10 | 6 | 0.6 | 3428 / 4073 | throttle | 0 |
| aimbot | moderate | 10 | 0 | 0.0 | not detected | none | 0 |
| aimbot | obvious | 10 | 0 | 0.0 | not detected | none | 0 |
| aimbot | subtle | 10 | 3 | 0.3 | 2464 / 3053 | disconnect | 1 |
| clock_jump | moderate | 10 | 7 | 0.7 | 723 / 4254 | throttle | 0 |
| clock_jump | obvious | 10 | 6 | 0.6 | 15 / 1931 | throttle | 0 |
| clock_jump | subtle | 10 | 9 | 0.9 | 16 / 339 | disconnect | 2 |
| flood | moderate | 10 | 10 | 1.0 | 240 / 324 | disconnect | 10 |
| flood | obvious | 10 | 10 | 1.0 | 176 / 216 | disconnect | 10 |
| flood | subtle | 10 | 10 | 1.0 | 696 / 994 | disconnect | 9 |
| replay | moderate | 10 | 10 | 1.0 | 142 / 389 | disconnect | 10 |
| replay | obvious | 10 | 10 | 1.0 | 129 / 155 | disconnect | 9 |
| replay | subtle | 10 | 10 | 1.0 | 150 / 1055 | disconnect | 8 |
| speed | moderate | 10 | 10 | 1.0 | 1026 / 1083 | disconnect | 6 |
| speed | obvious | 10 | 10 | 1.0 | 564 / 583 | disconnect | 7 |
| speed | subtle | 10 | 10 | 1.0 | 2436 / 2572 | disconnect | 6 |
| teleport | moderate | 10 | 3 | 0.3 | 3784 / 4209 | disconnect | 1 |
| teleport | obvious | 10 | 10 | 1.0 | 1906 / 4271 | disconnect | 6 |
| teleport | subtle | 10 | 4 | 0.4 | 2348 / 3029 | throttle | 0 |
| triggerbot | moderate | 10 | 8 | 0.8 | 1968 / 4837 | disconnect | 1 |
| triggerbot | obvious | 10 | 3 | 0.3 | 4545 / 4774 | throttle | 0 |
| triggerbot | subtle | 10 | 2 | 0.2 | 3799 / 4635 | throttle | 0 |
| wall_clip | moderate | 10 | 10 | 1.0 | 64 / 104 | throttle | 0 |
| wall_clip | obvious | 10 | 10 | 1.0 | 62 / 94 | throttle | 0 |
| wall_clip | subtle | 10 | 10 | 1.0 | 70 / 96 | throttle | 0 |

The aimbot and triggerbot rows that show detections were caught by
`aim_snap_exceeded` and `movement_intent_queue_full`, not by the dedicated
aim precision and trigger timing rules. Those two rules fired in none of the
270 cheat runs. The aim precision rule needs a mean aim error within 0.002
radians of the server's current target position. A client-side aimbot aims
at snapshot positions that are about 50 ms old. Treat aimbot and
triggerbot as undetected by design in this build.

Missed or partly missed at subtle strength (T3): teleport 6 of 10, aim snap
4 of 10, aimbot 7 of 10, triggerbot 8 of 10 and clock jump 1 of 10. Obvious
triggerbot was caught in only 3 of 10 runs and obvious clock jump in 6 of 10.
Obvious teleport was caught in every run but its p95 of 4271 ms sits close to
the 5 second limit. A separate demo run on calibration seed 4171 missed it
inside a 6 second session, recorded in `docs/demo-output.txt`.

## Legitimate runs

208 bots ran in 13 servers of 16 for 10 seconds each. Latency was drawn from
0 to 150 ms, jitter from 0 to 50 ms and loss from 0 to 2 percent per run.
107 runs peaked at review, 13 at throttle and none at disconnect. The rules
behind the 13 restricted runs were `claimed_position_desync` with
`movement_intent_queue_full` (8 runs), `claimed_position_desync` with
`movement_rate_exceeded` (3), all three together (1) and `aim_snap_exceeded`
with `movement_intent_queue_full` (1). 11 of the 13 had jitter of 10 ms or
more. Jittered inputs reach the server in bursts that exceed the 60 Hz drain
and the token bucket. This is a T2 miss. The thresholds were not retuned
against these seeds.

Evidence completeness: the 12344 `rule_detection` lines across all cheat and
legitimate cohorts matched 12344 evidence log records.

The ordinary bots paired with cheaters are not counted in T2. 38 of those 270
reached throttle and 7 were disconnected. Flood and replay cheaters share
the 127.0.0.1 rate bucket and connection with them, so these numbers say more
about the lab than about honest players.

## Scale

Each cohort ran 16, 32 or 64 ordinary bots for 20 seconds. Tick work is
measured from timer wake to snapshot publication in 50 microsecond buckets
and read from `/metrics`.

| Clients | Ticks sampled | Overruns | Tick work p50 (ms) | p95 (ms) | p99 (ms) | Server CPU (s) | Server RSS (MB) |
|---:|---:|---:|---:|---:|---:|---:|---:|
| 16 | 1075 | 0 | 0.20 | 2.65 | 3.75 | 5.75 | 13.6 |
| 32 | 934 | 2 | 0.45 | 6.10 | 9.10 | 11.75 | 13.6 |
| 64 | 445 | 89 | 11.70 | 23.45 | 33.45 | 11.39 | 14.1 |

The tick count is lower than 60 per second because the loop skips ahead when
it falls behind. At 64 clients the server completed 445 ticks and overran 89,
so it did not hold 60 Hz. The Python clients ran on the same CPU, which
inflates every number in this table.

## Client

T7 ran the Godot 4.7.2 client in `--smoke` mode through
`tools/cheatsim/netem.py`, which adds 100 ms in each direction (about 200 ms
round trip). Loss is modelled as a 200 ms retransmission stall on 2 percent
of TCP segments because the stream cannot drop bytes. Each run logged 200
snapshots. Median correction was 0.0 and p95 was 0.167 world units in both
runs. The largest single correction was 7.17 units at 0 percent loss and
7.33 at 2 percent, both at the first snapshots after the client started
predicting.

T6 ran the client in `--match` mode with three hunting bots on a deathmatch
server. Player 9 reached 10 kills after 69.8 seconds. The client counted
player 9 at 10, player 10 at 9, player 8 at 2 and itself at 0, which matched
the server's ROUND_END ranking for all four rows. The match raised no
detections.

## Not covered

Real players, other machines and networks with packet reordering are not
covered. Fly cheats do not apply because the simulation is two dimensional.
