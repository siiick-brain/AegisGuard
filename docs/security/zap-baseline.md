# ZAP baseline scan

Scanned 2026-11-30 with ZAP 2.17.1 from
`ghcr.io/zaproxy/zaproxy@sha256:d0fa70b1d435b883ed66ab97f8b50a5406dc75e9fbaeef80a8884293c8f9437c`.
`python -m tools.zap_baseline` starts a throwaway server bound to 127.0.0.1
and points the container at its admin HTTPS port through Docker Desktop's
`host.docker.internal`. No other host was scanned. The game listener speaks a
binary protocol and is out of scope for a web scanner.

Two passes ran. The first targeted `/healthz` without a client certificate.
The second targeted `/metrics` with a lab client certificate in a PKCS 12
file, which exercises the mutual TLS routes. Reports land in
`artifacts/zap/` with the console log in `artifacts/logs/zap-baseline.log`.

## Finding fixed before the recorded scan

The first scan could not crawl at all. Every Java connection after the first
ended with a TLS `internal_error` alert. The admin context verifies client
certificates but set no session ID context, so OpenSSL refused each resumed
session. Commit `fix: allow admin TLS resumption and harden headers` sets the
context. `tests/python/test_admin_tls.py` resumes a session with
`openssl s_client` and failed on the old server before passing on the fix.

That scan also raised three low-risk warnings: missing HSTS,
`X-Content-Type-Options` and `Cross-Origin-Resource-Policy` headers. The same
commit adds them with `Cache-Control: no-store` and the header test covers all
four.

## Recorded result

| Pass | FAIL | WARN | PASS |
|---|---:|---:|---:|
| `/healthz` without a client certificate | 0 | 2 | 66 |
| `/metrics` with a client certificate | 0 | 2 | 66 |

| Alert | Risk (confidence) | Instances | Remediation |
|---|---|---:|---|
| Non-Storable Content | Informational (Medium) | 4 | None. `no-store` is intended for admin data |
| Re-examine Cache-control Directives | Informational (Low) | 1 | None. The directive is deliberate |

A clean baseline does not prove the endpoint is secure. The baseline is a
passive scan with a short spider and no authenticated active attack.
