# Coverage report

## Scope

The threshold applies to the core source modules under `server/src`. It
includes the protocol, movement and anti-cheat logic, spatial index, replay,
session store, simulation and network service. The executable entry point
(`main.cpp`) and configuration adapter (`server_config.cpp`) are outside this
core-module gate. Compiler-generated exception edges are excluded because
they are not application decision branches. The line and branch thresholds
remain 90 percent and 80 percent.

## Latest local measurement

Measured 2026-12-01 after the wave two merges in a clean `build-coverage`
tree. The first measurement failed the gate at 85.7 percent of lines and 73.4
percent of branches. Two causes were found. The live Python tests stopped the
server with a kill, so gcov never wrote the listener's counters. They now stop
it with CTRL_BREAK and it exits 0. The wire decoders, simulation, replay
limits and quadtree guards also lacked edge-case tests, which were added.

Run from a shell that puts the MSYS2 UCRT64 `bin` directory first on `PATH`.

```powershell
cmake -S . -B build-coverage -G Ninja -DCMAKE_BUILD_TYPE=Debug -DAEGIS_COVERAGE=ON -DBUILD_TESTING=ON
cmake --build build-coverage --parallel 4
ctest --test-dir build-coverage --output-on-failure --no-tests=error
python -m gcovr -j 4 -r . build-coverage --filter 'server/src/.*' --exclude 'server/src/main.cpp' --exclude 'server/src/server_config.cpp' --exclude-throw-branches --fail-under-line 90 --fail-under-branch 80 --print-summary
```

## Measured result and remaining limitations

| Metric | Measured | Required | Result |
|---|---:|---:|---|
| Line coverage, core | 91.7% (1882/2053) | 90% | Threshold pass |
| Branch coverage, core | 80.3% (1595/1986) | 80% | Threshold pass |
| Function coverage, core | 97.7% (173/177) | Informational | Reported |
| Lines, core plus `server/game`, `server/net` and `server/ratelimit` | 91.4% (2131/2331) | Informational | Reported |
| Branches, same wider scope | 80.0% (1876/2346) | Informational | Reported |
| Coverage CTest | 205/205 passed | All tests pass | Pass |

`network_service.cpp` remains the weakest file, at 67.5 percent of
branches. Most of the uncovered branches are listener error and teardown
paths. Remote CI coverage remains unverified until the workflow runs.
Logs: `artifacts/logs/coverage-core.log`, `artifacts/logs/coverage-wide.log`
and `artifacts/logs/coverage-ctest.log`.
