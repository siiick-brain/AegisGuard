# Resolve hits with server-side hitscan

Use hitscan with a server-owned position history. The client sends a tick
reference and aim. The server determines the target and damage. Projectile
simulation would require additional replicated actors and collision state.

The listener publishes the health removed in an accepted HIT. It rejects an
out-of-window fire reference without changing health. The current tick and
the previous 12 ticks are eligible by default. Fire cooldown is per player.

- `NetworkServiceTest.AuthenticatedFireUsesServerValidatedHitAndHealth`
- `NetworkServiceTest.SendsOutOfWindowFireRejectWithoutChangingHealth`
- `CombatTest.MissConsumesCooldownAndOtherPlayerCanFireIndependently`
