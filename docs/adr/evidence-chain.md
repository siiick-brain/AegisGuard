# Chain detector evidence in append order

Verified by `tests/python/test_snapshots.py::test_live_snapshot_stream_and_slow_peer_metric`.
The live test records a detector finding, checks that the record omits the
demo credential and verifies the chain against a separate checkpoint.

Configure both `evidence_log_path` and `evidence_checkpoint_path` to enable
recording. Use distinct files. The listener appends an opaque session ID,
server tick, rule and measurements with a digest linked to the previous
record. It stops on a write failure. On restart, it verifies the existing
log against the expected count and digest in the checkpoint before appending.

Protect the trusted count and digest independently of the log. An operator
who can change both files can recompute the chain. The format lets an operator
detect tampering, reordering and truncation against an independent checkpoint.
The writer flushes both streams on append. Operational crash durability
remains Not verified.

Run `aegisguard_evidence_verify <log> <trusted-count> <trusted-digest>` with
values obtained from the independently retained checkpoint.
