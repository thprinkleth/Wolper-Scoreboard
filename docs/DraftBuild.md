# Draft scoreboard

The scoreboard compiles with `WOLPER_SCOREBOARD_DRAFT=1` and
`WOLPER_SCOREBOARD_DRAFT_REDACT_ENEMIES=1`. It opens during the draft, shows
teammates and their picks, and prefetches the lobby from Tempest Stats.

Enemies who are not flagged as cheaters are redacted before the snapshot
reaches the UI: they show only as "Redacted", with no name, stats, ELO, party
or profile click. Enemies flagged as cheaters by Tempest Stats are shown in
full except for their picks, and a draft alert banner tells the player whenever
any lobby member is flagged.

Only picks the game shows for the player's own team are read
(`DraftPicks.cpp`). When the game cannot say who is an ally, only the local
player's pick is read; name matching still groups the roster but never decides
whether a pick is shown.

The cold draft, lobby, collection and API sources (along with the shared
`MatchMessages.cpp`) are built through the Arkari obfuscation toolchain with
control-flow flattening and constant encryption when `WOLPER_OBFUSCATE` is
enabled. Every scoreboard link regenerates its PDB so old debug data cannot
carry over from a previous build.
