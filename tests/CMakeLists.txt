add_executable(test_shadowfix test_shadowfix.c)
target_include_directories(test_shadowfix PRIVATE "${PROJECT_SOURCE_DIR}/include")
target_link_libraries(test_shadowfix PRIVATE minhook e1400patch_core)
add_test(NAME shadowfix COMMAND test_shadowfix "${PROJECT_SOURCE_DIR}/patches/shadowfix")

# Tests without game files (they also run in CI).
add_executable(test_fadefix test_fadefix.c ../patches/fadefix/fadefix.c)
target_include_directories(test_fadefix PRIVATE "${PROJECT_SOURCE_DIR}/include")
add_test(NAME fadefix COMMAND test_fadefix)

add_library(fixture_target SHARED fixture_target.c)
set_target_properties(fixture_target PROPERTIES PREFIX "")
add_library(fixture_patch SHARED fixture_patch.c)
target_include_directories(fixture_patch PRIVATE "${PROJECT_SOURCE_DIR}/include")
set_target_properties(fixture_patch PROPERTIES PREFIX "")
add_library(fixture_failing_patch SHARED fixture_failing_patch.c)
target_include_directories(fixture_failing_patch PRIVATE "${PROJECT_SOURCE_DIR}/include")
set_target_properties(fixture_failing_patch PROPERTIES PREFIX "")

add_executable(test_core test_core.c)
target_link_libraries(test_core PRIVATE e1400patch_core)
add_dependencies(test_core e1400patch_loader fixture_target fixture_patch fixture_failing_patch)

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

add_executable(fixture_game fixture_game.c)
add_library(fixture_game_patch SHARED fixture_game_patch.c)
target_include_directories(fixture_game_patch PRIVATE "${PROJECT_SOURCE_DIR}/include")
add_library(fixture_bad_runtime SHARED fixture_bad_runtime.c)
if(MSVC)
    target_sources(fixture_bad_runtime PRIVATE "${PROJECT_SOURCE_DIR}/src/loader/loader.def")
elseif(MINGW)
    target_link_options(fixture_bad_runtime PRIVATE -Wl,--kill-at)
endif()
add_executable(test_launch test_launch.c)
target_link_libraries(test_launch PRIVATE e1400patch_core)
add_dependencies(test_launch e1400patch_launch e1400patch_loader fixture_game fixture_game_patch fixture_bad_runtime)
add_test(NAME launch COMMAND test_launch
    $<TARGET_FILE:e1400patch_launch> $<TARGET_FILE:e1400patch_loader>
    $<TARGET_FILE:fixture_game> $<TARGET_FILE:fixture_game_patch>
    $<TARGET_FILE:fixture_bad_runtime> "${CMAKE_BINARY_DIR}/test-work")
set_tests_properties(launch PROPERTIES TIMEOUT 360)

# Fault controls exist only in this test runtime, never in the shipped loader.
add_library(fixture_test_loader SHARED ../src/loader/loader.c ../src/loader/memory.c)
target_compile_definitions(fixture_test_loader PRIVATE E1400PATCH_TESTING)
target_include_directories(fixture_test_loader PRIVATE "${PROJECT_SOURCE_DIR}/vendor/minhook/src")
target_link_libraries(fixture_test_loader PRIVATE e1400patch_core minhook)
add_library(fixture_edit_patch SHARED fixture_edit_patch.c)
target_include_directories(fixture_edit_patch PRIVATE "${PROJECT_SOURCE_DIR}/include")
set_target_properties(fixture_edit_patch PROPERTIES PREFIX "")
add_executable(test_edits test_edits.c)
target_link_libraries(test_edits PRIVATE e1400patch_core)
add_dependencies(test_edits fixture_test_loader fixture_edit_patch fixture_target)
foreach(scenario success bad_hash fail_apply overlap bad_size bad_flags wrong_target null_data bad_data undeclared
    empty too_long overflow hotpatch hook_then_edit edit_then_hook relocation iat future_size external_change
    protect_fail write_fail flush_fail restore_fail hook_fail fatal_rollback tampered_symbol tampered_relocation cross_page conflict dependency failed_dependency cycle failed_dependency_load
    local_symbols local_wrong_build local_bad_signature)
    add_test(NAME edits_${scenario} COMMAND test_edits
        $<TARGET_FILE:fixture_test_loader> $<TARGET_FILE:fixture_target> $<TARGET_FILE:fixture_edit_patch>
        "${CMAKE_BINARY_DIR}/test-work" "${scenario}")
endforeach()

# Compile the SDK example against the shipped header (not packaged as a game mod).
add_library(fixture_sdk_example MODULE ../examples/memory-edit/memory_edit.c)
target_include_directories(fixture_sdk_example PRIVATE "${PROJECT_SOURCE_DIR}/include")
target_compile_definitions(fixture_sdk_example PRIVATE EDIT_EXPECTED_HASH=0)
add_dependencies(test_edits fixture_sdk_example)

# Verify the shipped runtime itself and that it exports no test fault controls.
add_test(NAME edits_production COMMAND test_edits
    $<TARGET_FILE:e1400patch_loader> $<TARGET_FILE:fixture_target> $<TARGET_FILE:fixture_edit_patch>
    "${CMAKE_BINARY_DIR}/test-work" production)

add_executable(test_messagefilter test_messagefilter.c)
add_test(NAME messagefilter_wheel COMMAND test_messagefilter)

add_executable(test_messagefilter_notifications test_messagefilter_notifications.c)
target_include_directories(test_messagefilter_notifications PRIVATE "${PROJECT_SOURCE_DIR}/include")
add_test(NAME messagefilter_notifications COMMAND test_messagefilter_notifications)

add_executable(test_crash_patches test_crash_patches.c)
target_include_directories(test_crash_patches PRIVATE "${PROJECT_SOURCE_DIR}/include")
add_test(NAME crash_patches COMMAND test_crash_patches)

add_executable(test_residencefix test_residencefix.c)
target_include_directories(test_residencefix PRIVATE "${PROJECT_SOURCE_DIR}/include")
add_test(NAME residencefix COMMAND test_residencefix)

add_executable(test_quirk_fixes test_quirk_fixes.c)
target_include_directories(test_quirk_fixes PRIVATE "${PROJECT_SOURCE_DIR}/include")
add_test(NAME quirk_fixes COMMAND test_quirk_fixes)

add_executable(test_gravefix test_gravefix.c ../patches/gravefix/gravefix.c)
target_include_directories(test_gravefix PRIVATE "${PROJECT_SOURCE_DIR}/include")
add_test(NAME gravefix COMMAND test_gravefix)

add_executable(test_alchemyfix test_alchemyfix.c)
target_include_directories(test_alchemyfix PRIVATE "${PROJECT_SOURCE_DIR}/include")
add_test(NAME alchemyfix COMMAND test_alchemyfix)

add_executable(test_equipfix test_equipfix.c)
target_include_directories(test_equipfix PRIVATE "${PROJECT_SOURCE_DIR}/include")
add_test(NAME equipfix COMMAND test_equipfix)
