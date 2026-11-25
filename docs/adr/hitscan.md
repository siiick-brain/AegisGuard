# Resolve hits with server-side hitscan

Use hitscan with a server-owned position history. The client sends a tick
reference and aim. The server determines the target and damage. Projectile
simulation would require additional replicated actors and collision state.

The existing listener covers authenticated hits and rejects forged health or
hit claims. A 12-tick live rewind boundary and combat-specific cooldown are
planned. Record their acceptance results after the game and network code
is integrated.
