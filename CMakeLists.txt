set(WOLPER_SCOREBOARD_UI_SOURCES
    "${WOLPER_RUNTIME_ROOT}/products/scoreboard/src/Features/GameScoreboardCommands.cpp"
    "${WOLPER_RUNTIME_ROOT}/products/scoreboard/src/Features/PlayerAvatars.cpp"
    "${WOLPER_RUNTIME_ROOT}/products/scoreboard/src/Features/ScoreboardEditor.cpp"
    "${WOLPER_RUNTIME_ROOT}/products/scoreboard/src/Features/ScoreboardFormat.cpp"
    "${WOLPER_RUNTIME_ROOT}/products/scoreboard/src/Features/ScoreboardLegacyProfileView.cpp"
    "${WOLPER_RUNTIME_ROOT}/products/scoreboard/src/Features/ScoreboardLegacyView.cpp"
    "${WOLPER_RUNTIME_ROOT}/products/scoreboard/src/Features/ScoreboardLegacyWidgets.cpp"
    "${WOLPER_RUNTIME_ROOT}/products/scoreboard/src/Features/ScoreboardLiveView.cpp"
    "${WOLPER_RUNTIME_ROOT}/products/scoreboard/src/Features/ScoreboardLoadoutIcons.cpp"
    "${WOLPER_RUNTIME_ROOT}/products/scoreboard/src/Features/ScoreboardLoadoutView.cpp"
    "${WOLPER_RUNTIME_ROOT}/products/scoreboard/src/Features/ScoreboardMute.cpp"
    "${WOLPER_RUNTIME_ROOT}/products/scoreboard/src/Features/ScoreboardOverlay.cpp"
    "${WOLPER_RUNTIME_ROOT}/products/scoreboard/src/Features/ScoreboardProfileView.cpp"
    "${WOLPER_RUNTIME_ROOT}/products/scoreboard/src/Features/ScoreboardTheme.cpp"
    "${WOLPER_RUNTIME_ROOT}/products/scoreboard/src/Features/ScoreboardWidgets.cpp"
    "${WOLPER_RUNTIME_ROOT}/products/scoreboard/src/ScoreboardState.cpp"
    "${WOLPER_RUNTIME_ROOT}/products/scoreboard/src/ScoreboardProductExtension.cpp"
    "${WOLPER_RUNTIME_ROOT}/products/scoreboard/src/ScoreboardSettings.cpp"
    "${WOLPER_RUNTIME_ROOT}/products/scoreboard/src/ScoreboardShareCode.cpp"
    "${WOLPER_RUNTIME_ROOT}/products/scoreboard/src/ScoreboardUi.cpp")
# Cold draft, lobby, collection and API sources build through Arkari when
# WOLPER_OBFUSCATE is ON, with control-flow flattening and constant encryption.
# The scoreboard opens during draft with non-cheater enemies redacted. See
# docs/DraftBuild.md.
set(WOLPER_SCOREBOARD_SENSITIVE_SOURCES
    "${WOLPER_RUNTIME_ROOT}/products/scoreboard/src/Features/DraftLobby.cpp"
    "${WOLPER_RUNTIME_ROOT}/products/scoreboard/src/Features/DraftPicks.cpp"
    "${WOLPER_RUNTIME_ROOT}/products/scoreboard/src/Features/DraftRoster.cpp"
    "${WOLPER_RUNTIME_ROOT}/products/scoreboard/src/Features/LobbyRoster.cpp"
    "${WOLPER_RUNTIME_ROOT}/products/scoreboard/src/Features/LobbyTeamLabel.cpp"
    "${WOLPER_RUNTIME_ROOT}/products/scoreboard/src/Features/LobbyUpdates.cpp"
    "${WOLPER_RUNTIME_ROOT}/products/scoreboard/src/Features/PlayerProfileClient.cpp"
    "${WOLPER_RUNTIME_ROOT}/products/scoreboard/src/Features/ScoreboardDataCollector.cpp"
    "${WOLPER_RUNTIME_ROOT}/products/scoreboard/src/Features/ScoreboardDataStore.cpp"
    "${WOLPER_RUNTIME_ROOT}/products/scoreboard/src/Features/TempestStatsApi.cpp")
set(WOLPER_SCOREBOARD_SENSITIVE_NAMES
    DraftLobby
    DraftPicks
    DraftRoster
    LobbyRoster
    LobbyTeamLabel
    LobbyUpdates
    PlayerProfileClient
    ScoreboardDataCollector
    ScoreboardDataStore
    TempestStatsApi)
set(WOLPER_SCOREBOARD_COMPOSITION_SOURCE
    "${WOLPER_RUNTIME_ROOT}/products/scoreboard/src/ScoreboardProductComposition.cpp")

set(WOLPER_SCOREBOARD_STANDARD_DEFINITIONS
    WOLPER_SCOREBOARD_DRAFT=1
    WOLPER_SCOREBOARD_DRAFT_REDACT_ENEMIES=1)

# The Extra variant lives in a private repository checked out at extra/. An
# internal build that has it puts Extra in the all-in-one in place of this one.
set(WOLPER_SCOREBOARD_EXTRA_MANIFEST "${WOLPER_RUNTIME_ROOT}/products/scoreboard/extra/Extra.cmake")
if(WOLPER_INTERNAL_BUILD AND EXISTS "${WOLPER_SCOREBOARD_EXTRA_MANIFEST}")
    set(WOLPER_SCOREBOARD_STANDARD_ALL_IN_ONE)
else()
    set(WOLPER_SCOREBOARD_STANDARD_ALL_IN_ONE ALL_IN_ONE)
endif()

wolper_add_obfuscated_lib(WolperScoreboardSensitive
    INCLUDE_DIRS "${WOLPER_RUNTIME_ROOT}/products/scoreboard"
    DEFINITIONS ${WOLPER_SCOREBOARD_STANDARD_DEFINITIONS}
    SOURCES ${WOLPER_SCOREBOARD_SENSITIVE_SOURCES}
    CONSTENC ${WOLPER_SCOREBOARD_SENSITIVE_NAMES}
    FLATTEN ${WOLPER_SCOREBOARD_SENSITIVE_NAMES})

# Both variants are one product and share its version.
set(WOLPER_SCOREBOARD_VERSION 5.3.0)

wolper_add_product(
    TARGET WolperScoreboard OUTPUT WolperScoreboard
    SETTINGS_FILE "scoreboard.json" MENU_ID "WolperScoreboardMenu"
    VERSION ${WOLPER_SCOREBOARD_VERSION}
    PRODUCT_BIT 0 TAB 4
    PACKAGE WOLPER-SCOREBOARD.tempest PUBLIC ${WOLPER_SCOREBOARD_STANDARD_ALL_IN_ONE}
    COMPOSITION_SOURCE "${WOLPER_SCOREBOARD_COMPOSITION_SOURCE}"
    EXTRA_SOURCES ${WOLPER_SCOREBOARD_UI_SOURCES}
    EXTRA_DEFINITIONS ${WOLPER_SCOREBOARD_STANDARD_DEFINITIONS}
    EXTRA_INCLUDE_DIRECTORIES
        "${WOLPER_RUNTIME_ROOT}/products/scoreboard"
    EXTRA_LIBRARIES advapi32 WolperScoreboardSensitive WolperUpkTool)

if(WOLPER_INTERNAL_BUILD AND EXISTS "${WOLPER_SCOREBOARD_EXTRA_MANIFEST}")
    include("${WOLPER_SCOREBOARD_EXTRA_MANIFEST}")
    wolper_scoreboard_add_extra()
endif()

foreach(WOLPER_SCOREBOARD_TARGET WolperScoreboard WolperScoreboardExtra)
    if(TARGET ${WOLPER_SCOREBOARD_TARGET})
        # MSVC can retain removed sources in a reused PDB, even without incremental linking.
        add_custom_command(TARGET ${WOLPER_SCOREBOARD_TARGET} PRE_LINK
            COMMAND "${CMAKE_COMMAND}" -E rm -f "$<TARGET_PDB_FILE:${WOLPER_SCOREBOARD_TARGET}>"
            VERBATIM)
    endif()
endforeach()
