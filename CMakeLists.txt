set(WOLPER_SCOREBOARD_UI_SOURCES
    "${WOLPER_RUNTIME_ROOT}/src/Overlay/PlayerAvatars.cpp"
    "${WOLPER_RUNTIME_ROOT}/products/scoreboard/src/Features/GameScoreboardCommands.cpp"
    "${WOLPER_RUNTIME_ROOT}/products/scoreboard/src/Features/ScoreboardFormat.cpp"
    "${WOLPER_RUNTIME_ROOT}/products/scoreboard/src/Features/ScoreboardHitCounter.cpp"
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
# The scoreboard opens during draft: see docs/DraftBuild.md.
set(WOLPER_SCOREBOARD_SENSITIVE_SOURCES
    "${WOLPER_RUNTIME_ROOT}/products/scoreboard/src/Features/DraftLobby.cpp"
    "${WOLPER_RUNTIME_ROOT}/products/scoreboard/src/Features/DraftPicks.cpp"
    "${WOLPER_RUNTIME_ROOT}/products/scoreboard/src/Features/DraftRoster.cpp"
    "${WOLPER_RUNTIME_ROOT}/products/scoreboard/src/Features/LobbyRoster.cpp"
    "${WOLPER_RUNTIME_ROOT}/products/scoreboard/src/Features/LobbyTeamLabel.cpp"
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
    PlayerProfileClient
    ScoreboardDataCollector
    ScoreboardDataStore
    TempestStatsApi)
set(WOLPER_SCOREBOARD_COMPOSITION_SOURCE
    "${WOLPER_RUNTIME_ROOT}/products/scoreboard/src/ScoreboardProductComposition.cpp")

# Only an internal build shows who the enemies are during the draft.
if(WOLPER_INTERNAL_BUILD)
    set(WOLPER_SCOREBOARD_STANDARD_DEFINITIONS
        WOLPER_SCOREBOARD_DRAFT=1
        WOLPER_SCOREBOARD_DRAFT_REDACT_ENEMIES=0)
else()
    set(WOLPER_SCOREBOARD_STANDARD_DEFINITIONS
        WOLPER_SCOREBOARD_DRAFT=1
        WOLPER_SCOREBOARD_DRAFT_REDACT_ENEMIES=1)
endif()

# local/ can hold build steps of one's own for internal builds, which then also
# say what goes into the all-in-one.
set(WOLPER_SCOREBOARD_LOCAL_MANIFEST "${WOLPER_RUNTIME_ROOT}/products/scoreboard/local/Local.cmake")
if(WOLPER_INTERNAL_BUILD AND EXISTS "${WOLPER_SCOREBOARD_LOCAL_MANIFEST}")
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

set(WOLPER_SCOREBOARD_VERSION 5.5.1-postrelease)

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

set(WOLPER_SCOREBOARD_TARGETS WolperScoreboard)
if(WOLPER_INTERNAL_BUILD AND EXISTS "${WOLPER_SCOREBOARD_LOCAL_MANIFEST}")
    include("${WOLPER_SCOREBOARD_LOCAL_MANIFEST}")
    wolper_scoreboard_add_local()
endif()

foreach(WOLPER_SCOREBOARD_TARGET IN LISTS WOLPER_SCOREBOARD_TARGETS)
    if(TARGET ${WOLPER_SCOREBOARD_TARGET})
        # MSVC can retain removed sources in a reused PDB, even without incremental linking.
        add_custom_command(TARGET ${WOLPER_SCOREBOARD_TARGET} PRE_LINK
            COMMAND "${CMAKE_COMMAND}" -E rm -f "$<TARGET_PDB_FILE:${WOLPER_SCOREBOARD_TARGET}>"
            VERBATIM)
    endif()
endforeach()
