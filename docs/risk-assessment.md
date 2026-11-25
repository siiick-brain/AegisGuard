# Risk assessment

| Risk | Impact | Treatment | Status |
|---|---|---|---|
| Forged client position or hit | Incorrect world state or score | Derive movement and damage on the server | Existing listener tests |
| Slow snapshot consumer | Queue pressure and delayed delivery | Bound each connection queue and verify slow-peer handling | Planned live verification |
| False positive enforcement | Legitimate player loses access | Separate calibration and evaluation and check benign cases | Holdout evaluation planned |
| Edited detector history | Incorrect review decision | Chain records and verify against an independent checkpoint | Planned |
| Simulator escapes the lab | Traffic reaches an unintended system | Keep scenario generation local and verify destination restrictions | Planned integration evidence |

See the [wave 2 threat model](threat-model/wave-2.md) for the exact test map
and items that still need evidence.
