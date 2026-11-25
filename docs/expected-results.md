# Expected evaluation results

Predictions recorded before any evaluation measurements. Compare the recorded
results with each row. Preserve misses in the results record.

| Threshold | Quantity | Prediction |
|---|---|---|
| T1 | Obvious speed detection within 5 seconds at flag or higher | At least 100 percent of runs |
| T1 | Obvious teleport detection within 5 seconds at flag or higher | At least 100 percent of runs |
| T1 | Obvious aim snap detection within 5 seconds at flag or higher | At least 100 percent of runs |
| T1 | Obvious rate flood detection within 5 seconds at flag or higher | At least 100 percent of runs |
| T2 | Legitimate runs in the latency, jitter and loss cohort | At least 200 runs |
| T2 | Legitimate runs that reach restrict | At most 1 percent |
| T2 | Legitimate runs that reach kick or ban | Equals 0 runs |
| T3 | Subtle runs without a detection | At least 1 miss. Report rate and detection time by preset |
| T4 | Cases in which one weak signal reaches ban | Equals 0 cases |
| T5 | Tick p99 with 16 clients at 60 Hz | At most 16.6 ms |
| T5 | Additional scale cohorts with reported timings | Equals 2 cohorts at 32 and 64 clients |
| T6 | Completed rounds in a two-minute run with three bots | At least 1 round |
| T6 | Client and server score mismatches at round end | Equals 0 mismatches |
| T7 | Correction p95 at 100 ms latency and zero loss | At most 0.25 world units |
| T7 | Correction p95 at 100 ms latency and 2 percent loss | At most 0.5 world units |
