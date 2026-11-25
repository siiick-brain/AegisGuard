# Chain detector evidence in append order

Status: Planned.

Use a versioned canonical record format and include the previous record digest
in each new digest. Keep credentials and private keys out of the record. Verify
from a trusted checkpoint before relying on a chain.

An unkeyed digest detects modification relative to a trusted checkpoint.
An administrator who controls the full file can recompute the chain. Detecting
tail deletion requires an independently retained checkpoint.
