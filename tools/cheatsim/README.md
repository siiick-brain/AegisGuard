# Simulator fixtures

Generate deterministic JSONL labels from the checkout root.

```powershell
python -m tools.cheatsim.fixtures --seed 10427 --preset moderate
python -m pytest tools/cheatsim/tests
```

The output contains offline labels for detector experiments. Each label
identifies a scenario, preset, seed-derived run ID and simulation tick.
The run ID and tick remain stable when the seed and preset are repeated.
These labels contain no network observations or detection outcomes.

The protocol helper handles version 4 HELLO and INPUT frames using the
shared vectors. The address validator accepts literal loopback and RFC1918
addresses. The offline generator never opens sockets. Flight has no
fixture because the server simulation is two-dimensional.

A separate live smoke sends one ordinary INPUT to a local AegisGuard server.
It accepts a loopback address, a development CA for a certificate issued to
`localhost` and a demo token file outside the repository.

```powershell
python -m tools.cheatsim.smoke --port 9443 --ca C:/lab/ca.pem --token-file C:/lab/demo.token
```

The output records TLS negotiation and whether the connection remained open
after the frame. It does not measure detector accuracy or confirm an explicit
protocol acknowledgement.

## Legitimate bot traces

Generate a multi-bot trace with seeded aim noise and modeled network conditions.

```powershell
python -m tools.cheatsim.workload --seed 10427 --ticks 120 --count 3 --latency-ms 100 --jitter-ms 25 --loss-percent 2
```

Each bot follows four waypoints at 60 ticks per second. Its aim follows the
current heading after nine ticks with seeded noise. Each JSON line carries a
run ID, bot ID, input fields and simulated timing in milliseconds. A dropped
sample has a null delivery time. Delivery timestamps model the link without
changing the input or sending packets. The run ID includes the seed and
configuration. The same seed and arguments produce the same output.
