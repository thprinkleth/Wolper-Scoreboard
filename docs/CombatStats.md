# Scoreboard damage taken, self healing and hit rate

The normal scoreboard pairs damage dealt with estimated damage taken, and
healing done with observed self healing. The second line is muted and marked
`~`. Both share the existing column width and 40-unit player rows. Narrow
layouts retain the damage pair; its tooltip includes all four values.

## Native evidence

Inspected 2026-09-30 in the local `/Paladins.exe` Ghidra database. These
addresses document the analyzed binary; no runtime addresses, patches, or
native calls are introduced.

- `ATgRepInfo_Player::UpdateScore` at `0x1411d98f0` writes `r_Scores[3]`
  (`STYPE_DAMAGETAKEN`) from rounded stats `+0x1dc / (deaths + 1)`.
  Scoreboard multiplies by `deaths + 1` with 64-bit arithmetic for an estimate.
  It recalculates each snapshot because the average and deaths can replicate
  separately. No historical maximum or hit-event total is mixed into it.
- `ATgPawn::TrackSelfHealing` is reached through the named exec registration
  at `0x143783a10`, wrapper `0x140e2f710`, and pawn vtable slot `+0x1020`.
  Native `0x141250160` calls stats updater `0x14127bdd0`, which accumulates
  self healing at stats `+0x1cc`. `UpdateScore` does not replicate that field.
  `STYPE_BUFFVALUE` reads a different field (`+0x1d0`) and is not used as a
  substitute for self healing.
- `ATgPawn::FlashPawnHealed` at `0x141217c80` emits event `0x35` with
  `r_vFlashLocation.X = FOnHealedParams.fHealthChange`, `Y = fHealAmount`,
  and `Z = healer pawn ID` (or `-1`). Scoreboard counts positive finite X
  only when Z matches the recipient pawn's own ID. Healing received from
  other players and unattributed healing are excluded.

## Capture and limits

Capture runs on the existing game-thread update, every 250 ms, or every 50 ms
while a tab shows the hit rate or headshots, even when the scoreboard is closed.
It reads at most 512 linked pawns, retains at most 64 player cursors, and
consumes at most 32 events per player per poll. It does not modify the game's
flash queue or add a hook. Render snapshots contain values only; no engine
pointers cross to the render thread.

The first observation baselines retained history, and each event is counted
once. Respawns baseline the new pawn's queue and preserve the player's total.
Map/game changes, game-time rewinds and detected forward seeks reset totals.
Long capture gaps baseline queues again. Fractional healing ticks accumulate
before conversion to a display integer.

Self healing is an observed partial total, not the server's end-of-match
statistic. Loading late, disabled capture, queue overflow, replication range,
or healing without a resolvable self source can leave events missing. The
tooltip states these limits; unobserved data displays `--`.

## Hit rate and headshots

Both columns are off by default, and nothing is counted while no tab shows
them. `ScoreboardHitCounter` reads the primary fire's events (slot 1) from the
same queue. The hit rate is the shots that hit an enemy player out of all shots,
a volley of pellets counted once. Headshots are the share of those hits. The
server names no shot with a hit and can flash a projectile's shot twice; the
shared `src/Game/FlashEvents.h` and `src/Game/FireModes.h` settle both.

A cell shows `--` below 20 shots, below 10 hits, or without any headshot, as
most weapons have none. Only what was seen counts, as for self healing.

Run `.\build-tempest.ps1` and then `.\build-public-tempest.ps1` without arguments from the repository root. Live validation still needs a fresh match comparing
deaths, self healing, healing from teammates, respawns and consecutive matches.
