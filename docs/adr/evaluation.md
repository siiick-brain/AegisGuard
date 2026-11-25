# Keep evaluation seeds separate from calibration

Freeze the holdout in [Evaluation seeds](../evaluation-seeds.md). Tune on the
calibration cohort. Run the versioned workload against the holdout and compare
the result to [Expected results](../expected-results.md), including misses.

Store the run configuration alongside the output. Keep benign and labeled
scenario results separate. Missing or invalid observations leave the
corresponding threshold unverified.
