# Verify a release

Download these four assets from the same GitHub release and keep their
original filenames.

- aegisguard-linux-x86_64.tar.gz
- aegisguard-linux-x86_64.cdx.json
- SHA256SUMS
- SHA256SUMS.sigstore.json

In Bash, use the repository name and tag you intended to download. The
workflow pins Cosign v3.1.5. Verify the manifest signature before using its
hashes to verify the archive and the Syft CycloneDX SBOM.

~~~bash
repository='OWNER/aegisguard'
tag='vX.Y.Z'
identity="https://github.com/$repository/.github/workflows/release.yml@refs/tags/$tag"
cosign verify-blob --bundle SHA256SUMS.sigstore.json \
  --certificate-identity "$identity" \
  --certificate-oidc-issuer https://token.actions.githubusercontent.com SHA256SUMS &&
  sha256sum --strict --check SHA256SUMS
~~~

Run a negative check in a fresh temporary directory. The checksum command
must exit nonzero for the modified archive.

~~~bash
fixture="$(mktemp -d)"
cp SHA256SUMS aegisguard-linux-x86_64.tar.gz aegisguard-linux-x86_64.cdx.json "$fixture/"
printf '\n' >> "$fixture/aegisguard-linux-x86_64.tar.gz"
(cd "$fixture" && sha256sum --strict --check SHA256SUMS)
~~~

Verified on the v0.2.0-rc1 release assets. The bundle verified against
the release workflow identity for that tag and both assets matched their
hashes. A modified manifest, a different tag identity and a modified
archive each returned exit 1.

On Windows, where the cosign binary can stall before it prints anything,
sigstore-python performs the same check:

~~~bash
python -m sigstore verify identity --bundle SHA256SUMS.sigstore.json   --cert-identity "$identity"   --cert-oidc-issuer https://token.actions.githubusercontent.com SHA256SUMS
~~~

Godot and client isolation checks run when the client test entry point
lands. The Godot runner uses the 4.7.2 image digest declared in the
assurance workflow. Simulator unit tests run when its tests land.

The pinned workflow tooling includes Syft v1.55.0, Cosign v3.1.5,
Trivy v0.69.3 and Gitleaks v8.30.1. Local workflow syntax was checked
with actionlint v1.7.12.
