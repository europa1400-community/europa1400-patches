e1400_add_patch(crashlog SOURCES crashlog.c)
target_link_libraries(patch_crashlog PRIVATE bcrypt shlwapi)
