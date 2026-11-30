# Reconcile predicted input against server snapshots

Status: Planned.

Render predicted local movement immediately. When an authoritative snapshot
arrives, rebase to that state and replay only inputs newer than the processed
sequence in the snapshot. Use the shared simulation constants and measure
correction distance in world units.

Validate the result against T7 after live snapshots and the playable client are
available. Record the run configuration with both correction percentiles.
