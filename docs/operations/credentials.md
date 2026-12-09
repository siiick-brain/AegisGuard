# Production credentials and certificates

This document defines how an operator issues, provisions and rotates the
credentials AegisGuard uses. The demo provisions everything locally from
`config/demo.json`. Production must not reuse the demo files or the demo
issuance path.

## Credentials

| Credential | Used for | Loaded from | Lifetime |
|---|---|---|---|
| Server certificate chain and private key | TLS 1.3 on the game port and the admin port | `tls_certificate`, `tls_private_key` | Read once at start |
| Admin client CA | Verifying admin client certificates on `/status` and `/metrics` | `admin_ca_certificate` | Read once at start |
| Admin client certificate | An operator or scraper reading the admin endpoints | Held by the client | Set by the admin CA |
| Player session token | Authenticating a player connection | Issued by `SessionStore::issue` | Fixed lifetime, revocable |

The server keeps only a SHA-256 digest of each 32-byte session token with its
player ID and expiry. It revalidates the token on every frame and tick, so
expiry or revocation closes the connection.

## Player session issuance

The demo issues one token per demo player at start-up with a 1-hour lifetime
and writes each to a token file. That path exists for local demos only.

In production a login or matchmaking service decides who may play. It must:

1. Authenticate the player with its own account system.
2. Obtain a token from the game server's `SessionStore` for that player ID.
   Today `SessionStore` is in-process only. A production deployment adds an
   issuance call reachable only from the login service over mTLS or runs the
   login service in the same process. Neither exists yet. Do not expose
   token files as an issuance channel.
3. Deliver the token to the client over its existing authenticated channel.
   Never log the token or put it in a URL.
4. Use a lifetime no longer than one match plus reconnect time. 1 hour is the
   upper bound.
5. Revoke the token through `SessionStore::revoke` when the account is
   banned, logs out or the match ends.

Tokens come from the server's own `RAND_bytes`. The login service never
chooses token bytes.

## Server certificate

- Issue it from the operator's public or internal CA for the hostname that
  clients dial. The Godot client pins trust through its configured CA file.
- Use an ECDSA P-256 or RSA 3072 key generated on the host or in the secret
  store, never in a build.
- Mount the chain and key as secrets, as `config/container.example.json`
  shows under `/run/secrets`. Make the key file readable only by UID 65532,
  the user the image runs as.
- Keep validity at 90 days or less. Renew at two-thirds of the validity
  period.

## Admin CA and admin clients

- Use a dedicated private CA for admin clients. Never sign player or server
  certificates with it.
- Issue one client certificate per person or scraper, valid for 30 days or
  less. Revocation is by expiry and by rotating the CA. The server does not
  check CRLs or OCSP.
- Store the CA private key offline or in a KMS. The server receives only the
  CA certificate.

## Rotation

The server reads certificates only at start, so every rotation is a restart.
`tests/python/test_key_rotation.py` runs this sequence against a live server.

1. Issue the new material. For the admin CA, put the old and the new CA
   certificates in one PEM file so both client generations work during the
   overlap.
2. For the server certificate, give clients a trust store that holds both the
   old and the new issuing CA when the issuer changes.
3. Restart instances one at a time. A restart drops connected players and their
   in-memory sessions, so drain an instance before restarting it.
4. Check that the new chain verifies with `openssl s_client` and that
   `tests/python/test_admin_tls.py` passes against the instance.
5. After every client has moved, remove the old CA from the bundles and
   restart again.
6. Rotate immediately after a suspected key leak, without waiting for the
   overlap.

Session tokens need no rotation step. They expire on their own and restarts
invalidate them.

## Gaps before production

- No issuance endpoint for an external login service. Step 2 above.
- No hot reload of certificates. Every rotation is a drained restart.
- No CRL or OCSP check for admin client certificates. Short validity covers it.
