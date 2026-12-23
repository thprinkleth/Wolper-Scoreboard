# Draft scoreboard

The scoreboard compiles with `WOLPER_SCOREBOARD_DRAFT=1`. It opens during the
draft, shows teammates and their picks, and prefetches the lobby from Tempest
Stats. A draft alert banner tells the player whenever any lobby member is
flagged as a cheater there.

A public build (`WOLPER_SCOREBOARD_DRAFT_REDACT_ENEMIES=1`) redacts enemies who
are not flagged as cheaters before the snapshot reaches the UI: they show only
as "Redacted", with no name, stats, ELO, party or profile click. Flagged ones
are shown in full except for their picks. An internal build
(`WOLPER_INTERNAL_BUILD`) sets it to 0 and shows every enemy that way.

Only picks the game shows for the player's own team are read
(`DraftPicks.cpp`). When the game cannot say who is an ally, only the local
player's pick is read; name matching still groups the roster but never decides
whether a pick is shown.

The cold draft, collection and API sources (along with the shared
`MatchMessages.cpp` and `LobbyUpdates.cpp`) are built through the Arkari
obfuscation toolchain with control-flow flattening and constant encryption when
`WOLPER_OBFUSCATE` is enabled. Every scoreboard link regenerates its PDB so old
debug data cannot carry over from a previous build.
