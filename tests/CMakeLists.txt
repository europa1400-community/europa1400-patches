# Tests without game files (they also run in CI).
add_library(fixture_target SHARED fixture_target.c)
set_target_properties(fixture_target PROPERTIES PREFIX "")
# fixed base, no relocations: stands in for the game executable (identified by code hash in memory)
add_library(fixture_fixed SHARED fixture_fixed.c)
set_target_properties(fixture_fixed PROPERTIES PREFIX "" LINK_FLAGS "/DYNAMICBASE:NO /FIXED /BASE:0x31000000")
add_library(fixture_patch SHARED fixture_patch.c)
target_include_directories(fixture_patch PRIVATE "${PROJECT_SOURCE_DIR}/include")
set_target_properties(fixture_patch PROPERTIES PREFIX "")
add_library(fixture_failing_patch SHARED fixture_failing_patch.c)
target_include_directories(fixture_failing_patch PRIVATE "${PROJECT_SOURCE_DIR}/include")
set_target_properties(fixture_failing_patch PROPERTIES PREFIX "")

add_executable(test_core test_core.c)
target_link_libraries(test_core PRIVATE e1400patch_core)
add_dependencies(test_core e1400patch_loader fixture_target fixture_patch fixture_failing_patch fixture_fixed)

add_executable(test_cli test_cli.c)
target_link_libraries(test_cli PRIVATE e1400patch_core)
add_dependencies(test_cli e1400patch_cli fixture_target)
add_test(NAME cli COMMAND test_cli $<TARGET_FILE:e1400patch_cli> $<TARGET_FILE:fixture_target> "${CMAKE_BINARY_DIR}/test-work")

add_test(NAME core
    COMMAND test_core
        $<TARGET_FILE:e1400patch_loader>
        $<TARGET_FILE:fixture_target>
        $<TARGET_FILE:fixture_patch>
        $<TARGET_FILE:fixture_failing_patch>
        $<TARGET_FILE:fixture_fixed>
        "${CMAKE_BINARY_DIR}/test-work")

# netfix over loopback TCP: fixture_reader stands in for server.dll (same recv call pattern)
add_library(fixture_reader SHARED fixture_reader.c)
target_link_libraries(fixture_reader PRIVATE ws2_32)
set_target_properties(fixture_reader PROPERTIES PREFIX "")
add_executable(test_netfix test_netfix.c)
target_link_libraries(test_netfix PRIVATE ws2_32)
add_dependencies(test_netfix e1400patch_loader fixture_reader patch_netfix)
add_test(NAME netfix
    COMMAND test_netfix
        $<TARGET_FILE:e1400patch_loader>
        $<TARGET_FILE:fixture_reader>
        $<TARGET_FILE:patch_netfix>
        "${CMAKE_BINARY_DIR}/test-work")

# crashlog against a stand-in game executable (fixture_fixed): savegame log, crash report zip, anonymised paths
add_executable(test_crashlog test_crashlog.c)
target_link_libraries(test_crashlog PRIVATE e1400patch_core)
add_dependencies(test_crashlog e1400patch_loader fixture_fixed patch_crashlog)
add_test(NAME crashlog
    COMMAND test_crashlog
        $<TARGET_FILE:e1400patch_loader>
        $<TARGET_FILE:fixture_fixed>
        $<TARGET_FILE:patch_crashlog>
        "${CMAKE_BINARY_DIR}/test-work")

# harvestfix against a stand-in game executable (fixture_game): cancelled issuerless harvests, lease repair, rulers' leases
add_library(fixture_game SHARED fixture_game.c)
set_target_properties(fixture_game PROPERTIES PREFIX "")
add_executable(test_harvestfix test_harvestfix.c)
target_link_libraries(test_harvestfix PRIVATE e1400patch_core)
add_dependencies(test_harvestfix e1400patch_loader fixture_game patch_harvestfix)
add_test(NAME harvestfix
    COMMAND test_harvestfix $<TARGET_FILE:e1400patch_loader> $<TARGET_FILE:fixture_game> $<TARGET_FILE:patch_harvestfix>
        "${CMAKE_BINARY_DIR}/test-work")
add_test(NAME harvestfix-settings-off
    COMMAND test_harvestfix $<TARGET_FILE:e1400patch_loader> $<TARGET_FILE:fixture_game> $<TARGET_FILE:patch_harvestfix>
        "${CMAKE_BINARY_DIR}/test-work" --off)
