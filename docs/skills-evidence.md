# Skills evidence

One row per gate item. Verified rows link a file that exists and shows the
result. Paths under `artifacts/` are local outputs that are not committed.
Run `./scripts/verify-skills.ps1 -Strict` to check every row.

| # | Item | Status | Proof or cause |
|---:|---|---|---|
| 1 | Fresh C++20 build | Verified | artifacts/logs/merge-final-build.log |
| 2 | Forged position, health and hit rejected with state unchanged | Verified | tests/game/combat_test.cpp |
| 3 | Fixed-timestep determinism | Verified | tests/unit/simulation_test.cpp |
| 4 | Quadtree oracle, property tests and p50, p95 and p99 graph | Verified | benchmarks/results/spatial-query-percentiles.svg |
| 5 | Each detector has a test and false-positive tests | Verified | tests/unit/movement_anomaly_test.cpp |
| 6 | No disconnect from one weak signal | Verified | artifacts/eval/results.json |
| 7 | Hit validation with a rewind window | Verified | tests/game/combat_test.cpp |
| 8 | Evidence log tamper, reorder and truncation tests | Verified | tests/game/evidence_test.cpp |
| 9 | TLS 1.3 only, TLS 1.2 rejected, mutual TLS valid and invalid | Verified | tests/python/test_server_smoke.py |
| 10 | Key provisioning and rotation | Verified | tests/python/test_key_rotation.py |
| 11 | Signed build verifies and a tampered build fails | Not verified | Checksum tamper is shown in docs/verify.md. Cosign signing needs the owner-pushed tag |
| 12 | Rate limits per connection, player and IP including reconnect | Verified | tests/net/player_rate_limiter_test.cpp |
| 13 | Replay and sequence protection | Verified | tests/python/test_snapshots.py |
| 14 | JSON logs parse with no secrets | Verified | tests/unit/json_log_probe.cpp |
| 15 | Docker non-root and read-only | Not verified | The restored Dockerfile and Compose file resolve, but building the image downloads the Debian base and packages and awaits the owner's approval |
| 16 | Unit, property and mutation counts | Verified | artifacts/logs/ctest-final.log |
| 17 | Coverage thresholds | Verified | artifacts/logs/coverage-core.log |
| 18 | Fuzz and sanitizers | Not verified | A UBSan trap build passed 205/205 in artifacts/logs/ubsan-ctest.log. AddressSanitizer and libFuzzer need Clang, which is not installed |
| 19 | Golden vectors pass in C++, GDScript and Python | Verified | docs/protocol-vectors.json |
| 20 | Client connects, predicts and reconciles (T7) | Verified | artifacts/eval/client.json |
| 21 | Keyword and structure no-cheat tests | Verified | artifacts/logs/client-tests.log |
| 22 | Simulator refuses non-private addresses | Verified | tools/cheatsim/tests/test_evaluate.py |
| 23 | Each cheat has a recorded evaluation result | Verified | artifacts/eval/results.csv |
| 24 | T1 to T7 each Met or Missed | Verified | docs/evaluation.md |
| 25 | Scale results | Verified | artifacts/eval/results.json |
| 26 | Threat model matches controls | Verified | artifacts/logs/threat-test-map.log |
| 27 | ASVS-informed checklist | Verified | docs/security/application-security-checklist.md |
| 28 | Cloudflare notes say the game protocol is not covered | Not deployed | Nothing is deployed. Notes in docs/operations/cloudflare.md |
| 29 | CI jobs and remote status | Not verified | No push in this session, so no remote run exists for these commits |
| 30 | SBOM and release workflow valid | Verified | artifacts/logs/actionlint.log |
| 31 | Cross-project documents | Verified | SECURITY.md |
| 32 | Hygiene: authors, trailers, tooling files, gitleaks and style | Verified | artifacts/logs/hygiene.log |
| 33 | Tool and TDD logs have an entry per mapped tool | Verified | private/tool-log.md |
| 34 | Images present and linked | Verified | docs/images/gameplay.gif |
| 35 | Match rules tests | Verified | tests/unit/simulation_test.cpp |
| 36 | Enforcement notices reach the client | Verified | tests/unit/network_service_test.cpp |
| 37 | play-demo.ps1 runs | Verified | artifacts/logs/play-demo.log |
| 38 | Zero comment-style warnings in touched files | Verified | artifacts/logs/style-touched.log |
| 39 | git worktree list shows only the main folder | Not verified | Seven track worktrees remain. The owner created them and removes them |
| 40 | PROGRESS.md records the last green commit and no abandoned track | Verified | private/PROGRESS.md |
