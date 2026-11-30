# Secure development checklist

This project checklist is informed by the public description of
[IEC 62443-4-1:2018](https://webstore.iec.ch/en/publication/33615).

- [ ] Record security requirements with a failure condition before implementation.
- [ ] Review each changed trust boundary against the threat model.
- [ ] Verify changes with named tests and preserve negative results.
- [ ] Record defects with their regression tests and residual risk.
- [ ] Verify release signature identity and bytes before reporting a release as verified.
- [ ] Record supported versions and retirement decisions before withdrawing a version.
