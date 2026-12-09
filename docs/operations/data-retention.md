# Telemetry retention and deletion

This policy applies before AegisGuard collects persistent data about real
players. The repository runs only simulated and demo players today. Each value
below is a default for an operator to adopt or tighten. None is a legal
assessment. An operator with real players confirms the lawful basis, notice
and retention periods with their own counsel before enabling any persistent
store.

## What the server keeps

| Data | Where | Contents | Linkable to a player | Lifetime today |
|---|---|---|---|---|
| Session credential | Memory, `SessionStore` | SHA-256 digest of a 32-byte token, player ID and expiry | Yes | Until expiry, revocation or restart. Demo tokens expire after 1 hour |
| Demo token files | Disk, `token_file` and `token_file.<id>` | The raw demo token | Yes | Removed if provisioning fails. Otherwise kept until the operator deletes them |
| Rate limiter state | Memory | Source IP address and a token bucket | Yes | Bounded to `maximum_tracked_ip_rates` entries and evicted. Lost on restart |
| Detector history | Memory, `RuleDetector` | Player ID and recent observation ticks per rule | Yes | 120 ticks. Aim signals keep 3600 ticks. Lost on restart |
| Evidence log | Disk, `evidence_log_path`, opt-in | Random per-connection session ID, tick, rule and measurements, hash-chained | Only through the JSON log | Append-only until the operator rotates it |
| Evidence checkpoint | Disk, `evidence_checkpoint_path` | Record count and chain digest | No | Same as its log |
| JSON log on stderr | Wherever the operator ships stderr | Event names, rule detections with numeric player ID and tick, admin HTTP status | Yes | Set by the log pipeline |
| Replay sessions | Memory, test utility only | Player IDs and accepted inputs | Yes | Until the object is destroyed. Not connected to the network service |

The server does not log IP addresses, tokens or client certificates. The
evidence log does not contain the player ID. The JSON `rule_detection` line
carries the same tick and rule, so a reader holding both files can join them.
Treat the evidence log as personal data whenever the JSON log is kept.

## Retention defaults

| Data | Keep for | Reason |
|---|---|---|
| Rule detections in the JSON log | 30 days | Long enough to review an appeal of a throttle or kick |
| Evidence log segments | 90 days. Longer only while an appeal for a player in the segment is open | Supports enforcement decisions that cite it |
| Evidence checkpoints | As long as their segment | A checkpoint alone identifies no one |
| Other JSON log events | 14 days | Operations and incident response |
| Demo token files | Until the demo stops | They are credentials |
| Production metrics from `/metrics` | Operator choice | Aggregate counters with no player identifiers |

Raw inputs, positions and per-shot aim data are never written to disk. Adding
any of them needs a new row here first.

## Deletion

The evidence chain cannot drop single records without breaking verification.
Delete it by whole segment.

1. Rotate on a fixed schedule, daily by default. Stop the listener, record
   the segment's final count and digest from its checkpoint and start it with
   new `evidence_log_path` and `evidence_checkpoint_path` values. A new pair
   of paths starts a new chain.
2. Before rotation, verify the closing segment with
   `aegisguard_evidence_verify <log> <count> <digest>` and store the result
   with the segment.
3. After the retention period, delete the log and its checkpoint together.
   Keep a one-line deletion record with the segment dates, final digest and
   who deleted it.
4. Expire JSON logs in the log pipeline at the periods above.

A deletion request from a player covers their account data and the JSON log
lines that carry their player ID. Remove those lines in the log store. The
evidence segments that only a removed line could link to are then no longer
linkable. Delete them early if the operator has no open enforcement case that
needs them.

## Access

Only the operator's anti-cheat reviewers read evidence segments and rule
detections. Reviewers use a separate account from deployment and build
accounts. Keep the checkpoint where the account that writes the log cannot
change it. Otherwise one account could rewrite both and recompute the chain.

## Before enabling a persistent store

- Publish the player notice that states what is collected and for how long.
- Configure log expiry in the pipeline and test that it deletes.
- Schedule evidence rotation and the segment deletion job.
- Confirm that no new field adds raw input, an IP address or a credential.
