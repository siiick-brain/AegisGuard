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

## Ten runs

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
| 6 | Aim judged at the reported tick, a count-based precision rule and realistic aim cheats | T1 and T2 met. Every aimbot run detected |
| 7 | Trigger timing judged at the reported tick with a count rule, weighted statistical signals, human reaction for honest bots and 60 s aim runs | Triggerbot first detected. The host entered standby during the run, so treat it as superseded |
| 8 | Same code as run 7 | T1 to T7 met on a degraded host. See host conditions below |
| 9 | Same code as run 7, on mains power | T1 to T7 met. See run 9 below |
| 10 | Trigger reactions judged per alignment over the latest 8 | T1 to T7 met. This is the current result. See run 10 below |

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
radians. Run 5 followed the load experiment below. Runs 6 to 8 followed the aim
investigation below.

Run outputs: `artifacts/eval-run1/` through `artifacts/eval-run9/`. Run 9 cheat
results are in `artifacts/eval-run9-cheats/` with the log
`artifacts/logs/evaluation-run9-cheats.log`.

## Host conditions

All runs share one Windows laptop with the server. Runs 7 and 8 overlapped
Modern Standby, which suspends every process and later shows up as a jump of
many ticks. The Windows System log records standby inside run 8 from 20:25:28
to 20:27:34 local time. During run 8 the laptop was also on battery with the
CPU at 1.7 of 2.2 GHz. 22 run 8 runs overlapped the standby window. Excluding them
does not change any detection count beyond one obvious triggerbot run. The
legitimate cohort started after the standby and still reached review in 27
runs through `movement_intent_queue_full`, against 0 in runs 5 and 6 on mains
power. The 64 client scale cohort overran 93 ticks against 0 before. Read the
run 8 legitimate and scale numbers as results on a degraded host.

## Run 9

Run 9 repeated run 8 on mains power. Standby interrupted it once more: the lid
was closed at 21:27 and the laptop slept until 23:51. The Windows System log
gives both times. Every cohort that ran after 23:51 is clean. That covers the
208 legitimate runs, the scale cohorts, triggerbots, clock jump and replay.
Moderate and obvious aimbots overlapped the gap, so the whole cheat cohort ran
again from 00:15 to 00:37 with no power event in the log. The cheat numbers
below come from that rerun.

| Measure | Run 9 | Run 8 |
|---|---|---|
| Legitimate runs with any detection | 0 of 208 | 83 of 208, none above review |
| Ordinary bots paired with cheaters at restrict or above | 0 of 270 | 1 of 270 |
| T1 obvious speed, teleport, aim snap and flood within 5 s | 10 of 10 each | 10 of 10 each |
| Aimbot detected, subtle / moderate / obvious | 10 / 10 / 10 | 10 / 10 / 10 |
| Triggerbot detected, subtle / moderate / obvious | 4 / 6 / 8 | 3 / 6 / 9 |
| Subtle teleport detected | 9 of 10 | 8 of 10 |
| Clock jump detected, subtle / moderate / obvious | 7 / 10 / 3 | 8 / 8 / 5 |
| Single signal kicks (T4) | 0 | 0 |
| Tick p99 at 16 / 32 / 64 clients (ms) | 3.65 / 8.55 / 13.85 | 5.00 / 11.70 / 22.55 |
| Tick overruns at 16 / 32 / 64 clients | 0 / 3 / 2 | 0 / 0 / 93 |
| T7 correction p95 at 0 / 2 percent loss | 0.167 / 0.167 | 0.083 / 0.167 |
| T6 headless round | 3 of 4 passed | passed |

Subtle and moderate aim snap were again missed in every run. The first T6
attempt exited with code 1 and wrote no round rows. The harness deletes its
temporary directory, so that client log was lost. Three repeats with the log
copied out all passed with matching scores in 66 to 67 s. Evidence
completeness held: 9608 `rule_detection` lines in the cheat rerun matched 9608
evidence records. In the main run 10076 matched 10076. The tables
below still show run 8.

## Run 10

Run 10 measured the trigger timing changes on the evaluation seeds. It ran
from 13:54 to 14:23 on mains power under a wake lock. The System log shows no
power event. The Application log shows 60 graphics driver timeouts
(LiveKernelEvent 141) during the run.

| Measure | Run 10 | Run 9 |
|---|---|---|
| Legitimate runs with any detection | 0 of 208 | 0 of 208 |
| Ordinary bots paired with cheaters at restrict or above | 0 of 270 | 0 of 270 |
| T1 obvious speed, teleport, aim snap and flood within 5 s | 10 of 10 each | 10 of 10 each |
| Triggerbot detected, subtle / moderate / obvious | 8 / 10 / 9 | 4 / 6 / 8 |
| Triggerbot time to detect p50, subtle / moderate / obvious (s) | 28 / 31 / 24 | 39 / 24 / 52 |
| Aimbot detected, subtle / moderate / obvious | 10 / 10 / 10 | 10 / 10 / 10 |
| Subtle teleport detected | 7 of 10 | 9 of 10 |
| Clock jump detected, subtle / moderate / obvious | 10 / 9 / 7 | 7 / 10 / 3 |
| Single signal kicks (T4) | 0 | 0 |
| Tick p99 at 16 / 32 / 64 clients (ms) | 2.85 / 7.35 / 29.55 | 3.65 / 8.55 / 13.85 |
| Tick overruns at 16 / 32 / 64 clients | 0 / 1 / 103 | 0 / 3 / 2 |

The first T6 and T7 attempts failed. In T6 the Godot client stopped after 25 s
with "Server did not reply in time", which it reports after 6 s without a
frame. The server log shows no error. The 0 percent loss T7 case received no
snapshot. The 64 client cohort lost about 107 ticks. These parts were repeated
from 14:26 with no power event and no driver timeout:

- T6 passed 2 of 2 with matching scores in 61 and 66 s.
- T7 at 0 percent loss passed 5 of 6 repeats, with correction p95 of 0.083 to
  0.088 units. The failed repeat stopped after 111 of 200 snapshots.
- T7 at 2 percent loss passed every attempt, with correction p95 of 0.088 to
  0.167 units.
- The 64 client cohort measured a p99 of 16.8 ms with 14 overruns. 16 clients
  measured 2.65 ms.

The failed T6 round was a server bug. The server closes a connection after 1 s
without a frame. When the host stalled, an expired timeout could still run after
fresh client data had re-armed it. That closed a live connection. The last
snapshot was at 24.4 s and the server closed the session at 25.4 s. The timeout
now ignores a deadline that was replaced. The server also logs why it closed each
connection. After the fix 8 repeats passed T6 8 of 8 and T7 15 of 16. The
failed case was again 0 percent loss: the server logged a frame timeout, so the
client or the delay proxy sent nothing for 1 s.

Timing logs in the client and the proxy then found two more causes in 20 T7
runs:

- The host froze. The client main loop stopped for 7.6 to 17.5 s while Windows
  logged 15 graphics driver resets. These failures are not in the server.
- The speed rule flagged the honest client. The client claims the last position
  the server sent. When loss delays snapshots, that claim holds still, then
  catches up in one frame. The rule measured the catch-up against one frame
  interval. It now measures it against the time since the claim last changed.
  A claim must still lie on the server's recent track, so a cheat that idles
  and then jumps is still a desync.

After this fix T7 passed 24 of 24 cases in 12 repeats. A cheat suite rerun
matched run 10 for speed, flood, bounds and replay cheats. Moderate teleport
detection was 9 of 10. The miss fired no rule at all. The speed rule was
not the rule that caught moderate teleports in either run. The harness keeps
the client and server logs of any failed Godot run in
`artifacts/logs/client-failed/`.
Subtle teleport and clock jump moved within the spread seen across runs 1 to 9.
Evidence completeness held: 9802 `rule_detection` lines matched 9802 records.
Outputs: `artifacts/eval-run10/` and the repeats in `artifacts/eval-run10-*`.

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

In runs 6 to 8 every aimbot run was detected. The precision rule fired in 9 of
10 obvious runs in run 6 and 10 of 10 in run 8. Subtle and moderate aimbots add
aim noise of 0.03 and 0.01 radians, far above 1 mrad. They were caught by
`aim_snap_exceeded`, because the aimbot turns instantly to each new target.

The triggerbot needed three more changes, again found on calibration seeds.

- Reaction time was measured against current positions and required 8
  reactions under 65 ms within 12 ms of each other, which network jitter alone
  breaks. Every input is now judged at its reported tick. At least 7 of 8
  reactions at 100 ms or less now raise the signal. The time comes from the server
  clock, which the client cannot fake.
- Each aim signal already summarises 8 shots, so two arrive tens of seconds
  apart and never met inside the 2 s observation window. Precision and trigger
  signals now count as two observations in a 60 s window. Disconnect still
  needs a second rule.
- The honest bot fired the moment its crosshair reached a target, which is
  what a triggerbot does. It now waits a fresh 180 to 350 ms after each
  alignment. Aim cheat runs last 60 s so a triggerbot fires enough reactions
  to judge.

In run 8 the trigger timing rule detected 9 of 10 obvious, 6 of 10 moderate
and 3 of 10 subtle triggerbot runs, after 15 to 59 s. Each detection needs about
8 kills. Every kill also leaves the target dead for 3 s, so detection is slow.
The few aimbot and triggerbot detections in run 1 came from the input bursts
that run 2 removed.

After run 9 two more changes were found on calibration seeds. Run 10 is the
first evaluation run with them.

- A target that stopped walking reset the alignment clock. When it moved
  again, a shot aimed 300 ms earlier counted as a 30 ms reaction. That can
  flag an honest player. A pause now keeps the alignment. A shot at a still
  target uses up that alignment without being judged.
- Reactions were judged in fixed batches of 8. A batch with 6 fast
  reactions was thrown away. The latest 8 are now judged after every reaction
  against the same 7 of 8 at 100 ms. A flag clears the history.

Both versions ran back to back on the calibration seeds under a wake lock,
with no power event in the System log. Each run had 5 runs per triggerbot
preset, 128 legitimate bots, 40 paired targets and 10 honest bots hunting for
60 s.

| Calibration | Before | After |
|---|---|---|
| Subtle triggerbot | 2 of 5 | 4 of 5 |
| Moderate triggerbot | 4 of 5 | 5 of 5 |
| Obvious triggerbot | 4 of 5 | 5 of 5 |
| Honest bots with any detection | 0 of 178 | 0 of 178 |

Detection still takes 24 to 56 s, because each sample needs a new alignment.
An earlier calibration attempt that overlapped standby showed 1 of 5 subtle
and three honest bots with trigger signals. It is not counted.

## Results by threshold

| Threshold | Run 8 | Runs 1 / 2 / 3 / 4 / 5 / 6 |
|---|---|---|
| T1 obvious cheats flagged within 5 s | Met. Speed, teleport, aim snap and flood 10 of 10 each | Met / missed (teleport 6) / met / met / met / met |
| T2 legitimate runs at restrict or above | Met. 0 of 208. 27 reached review on the degraded host | 13 / 0 / 0 / 0 / 0 / 0 |
| T2 legitimate runs kicked | Met. 0 of 208 | 0 / 0 / 0 / 0 / 0 / 0 |
| T3 subtle cheats | Reported. Misses listed below | Reported |
| T4 one weak signal reaching disconnect | Met. 0 runs | 0 / 0 / 0 / 0 / 0 / 0 |
| T5 tick p99 with 16 clients at 60 Hz | Met. 5.00 ms against 16.6 ms | 3.75 / 1.55 / 1.80 / 3.95 / 2.10 / 1.50 ms |
| T6 headless round with 3 bots and matching scores | Met. 66.5 s, 0 mismatches | Met in each recorded run |
| T7 correction p95 at 100 ms and 0 percent loss | Met. 0.083 world units against 0.25 | 0.167 / 0.083 / 0.167 / 0.084 / 0.088 / 0.088 |
| T7 correction p95 at 100 ms and 2 percent loss | Met. 0.167 world units against 0.5 | 0.167 in every run |

## Cheat runs

| Cheat | Preset | Run 8 detected | Within 5 s | Runs 1 to 7 detected | Time to detect p50 / p95 (ms) | Highest action | Kicked |
|---|---|---:|---:|---|---|---|---:|
| aim_snap | moderate | 0 of 10 | 0 | 8 / 0 / 1 / 0 / 0 / 0 / 0 | not detected | none | 0 |
| aim_snap | obvious | 10 of 10 | 10 | 10 / 10 / 10 / 10 / 10 / 10 / 10 | 193 / 346 | throttle | 0 |
| aim_snap | subtle | 0 of 10 | 0 | 6 / 0 / 0 / 0 / 0 / 0 / 0 | not detected | none | 0 |
| aimbot | moderate | 10 of 10 | 1 | 0 / 0 / 0 / 0 / 0 / 10 / 10 | 15375 / 18932 | throttle | 0 |
| aimbot | obvious | 10 of 10 | 1 | 0 / 0 / 0 / 0 / 0 / 10 / 10 | 13351 / 18890 | disconnect | 2 |
| aimbot | subtle | 10 of 10 | 2 | 3 / 0 / 0 / 0 / 0 / 10 / 10 | 13510 / 30248 | throttle | 0 |
| clock_jump | moderate | 8 of 10 | 8 | 7 / 8 / 8 / 8 / 9 / 6 / 8 | 100 / 779 | throttle | 0 |
| clock_jump | obvious | 5 of 10 | 5 | 6 / 6 / 6 / 5 / 5 / 4 / 5 | 27 / 2302 | throttle | 0 |
| clock_jump | subtle | 8 of 10 | 8 | 9 / 10 / 7 / 8 / 8 / 8 / 9 | 16 / 325 | disconnect | 1 |
| flood | moderate | 10 of 10 | 10 | 10 / 10 / 10 / 10 / 10 / 10 / 10 | 300 / 316 | throttle | 0 |
| flood | obvious | 10 of 10 | 10 | 10 / 10 / 10 / 10 / 10 / 10 / 10 | 182 / 204 | disconnect | 10 |
| flood | subtle | 10 of 10 | 10 | 10 / 10 / 10 / 10 / 10 / 10 / 10 | 1036 / 1131 | throttle | 0 |
| out_of_bounds | moderate | 10 of 10 | 10 | 10 / 10 / 10 / 10 / 10 / 10 / 10 | 88 / 116 | throttle | 0 |
| out_of_bounds | obvious | 10 of 10 | 10 | 10 / 10 / 10 / 10 / 10 / 10 / 10 | 98 / 112 | throttle | 0 |
| out_of_bounds | subtle | 10 of 10 | 10 | 10 / 10 / 10 / 10 / 10 / 10 / 10 | 86 / 113 | throttle | 0 |
| replay | moderate | 10 of 10 | 10 | 10 / 10 / 10 / 10 / 10 / 10 / 10 | 404 / 414 | throttle | 0 |
| replay | obvious | 10 of 10 | 10 | 10 / 10 / 10 / 10 / 10 / 10 / 10 | 151 / 168 | throttle | 0 |
| replay | subtle | 10 of 10 | 10 | 10 / 10 / 10 / 10 / 10 / 10 / 10 | 1078 / 1089 | review | 0 |
| speed | moderate | 10 of 10 | 10 | 10 / 10 / 10 / 10 / 10 / 10 / 10 | 348 / 376 | disconnect | 7 |
| speed | obvious | 10 of 10 | 10 | 10 / 10 / 10 / 10 / 10 / 10 / 10 | 193 / 212 | disconnect | 8 |
| speed | subtle | 10 of 10 | 10 | 10 / 10 / 10 / 10 / 10 / 10 / 10 | 721 / 776 | disconnect | 8 |
| teleport | moderate | 10 of 10 | 10 | 3 / 4 / 10 / 10 / 10 / 10 / 10 | 1330 / 2622 | throttle | 0 |
| teleport | obvious | 10 of 10 | 10 | 10 / 6 / 10 / 10 / 10 / 10 / 10 | 89 / 706 | disconnect | 2 |
| teleport | subtle | 8 of 10 | 8 | 4 / 0 / 7 / 6 / 6 / 7 / 10 | 1717 / 3150 | throttle | 0 |
| triggerbot | moderate | 6 of 10 | 0 | 8 / 0 / 0 / 0 / 0 / 0 / 6 | 52736 / 57238 | review | 0 |
| triggerbot | obvious | 9 of 10 | 0 | 3 / 0 / 0 / 0 / 0 / 0 / 4 | 51436 / 55947 | throttle | 0 |
| triggerbot | subtle | 3 of 10 | 0 | 2 / 0 / 0 / 0 / 0 / 0 / 2 | 24542 / 49764 | review | 0 |

`out_of_bounds` was recorded as `wall_clip` before run 5. The arena has no
internal walls, so the cheat claims positions outside the world bounds.

Kicks fell from run 4 onward for moderate and subtle flood, every replay
preset and obvious aim snap. Disconnect needs six observations of one rule
plus two of another. The reconnect aim bug had been adding aim snap
observations to every cheater that got disconnected, which supplied that
second rule.

Missed in run 8 (T3): subtle and moderate aim snap in every run, triggerbot in
7 of 10 subtle, 4 of 10 moderate and 1 of 10 obvious runs, subtle teleport in 2
of 10, obvious clock jump in 5 of 10 and moderate and subtle clock jump in 2 of
10 each. Aimbots and triggerbots were never detected within 5 s.

## Legitimate runs

208 bots ran in 13 servers of 16 for 10 seconds each. Latency was drawn from
0 to 150 ms, jitter from 0 to 50 ms and loss from 0 to 2 percent per run.
In run 8 none reached throttle. 27 reached review and 56 observe, all through
`movement_intent_queue_full`, `movement_rate_exceeded` or one `speed_exceeded`,
on the degraded host described above. Of the 270 ordinary bots paired with
cheaters, which T2 does not count, 6 reached review and 1 throttle.

Evidence completeness: the 9976 `rule_detection` lines in run 8 matched 9976
evidence log records.

## Scale

Each cohort ran 16, 32 or 64 ordinary bots for 20 seconds. Tick work is
measured from timer wake to snapshot publication in 50 microsecond buckets
and read from `/metrics`.

| Clients | Run 8 p50 (ms) | p95 (ms) | p99 (ms) | Overruns | Ticks | Runs 5 / 6 / 7 p99 (ms) |
|---:|---:|---:|---:|---:|---:|---|
| 16 | 0.25 | 3.60 | 5.00 | 0 | 1222 | 2.10 / 1.50 / 3.25 |
| 32 | 0.45 | 8.20 | 11.70 | 0 | 1214 | 5.10 / 2.60 / 5.95 |
| 64 | 0.75 | 18.30 | 22.55 | 93 | 1205 | 8.40 / 4.60 / 11.65 |

Run 6 held 60 Hz at 64 clients with no overruns. Run 8 on battery overran 93
of 1205 ticks at 64 clients. The Python
clients run on the same machine, which inflates every number here.

## Client

T7 ran the Godot 4.7.2 client in `--smoke` mode through
`tools/cheatsim/netem.py`, which adds 100 ms in each direction (about 200 ms
round trip). Loss is modelled as a 200 ms retransmission stall on 2 percent
of TCP segments because the stream cannot drop bytes. Each run logged 200
snapshots and the median correction was 0.0. The largest corrections occur at
the first snapshots after the client starts predicting.

T6 ran the client in `--match` mode with three hunting bots on a deathmatch
server. In run 8 the round ended after 66.5 seconds and the client matched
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
