e1400_add_patch(messagefilter SOURCES messagefilter.c notifications.c)
target_link_libraries(patch_messagefilter PRIVATE user32)
configure_file(README.md "${E1400_STAGE}/patches/messagefilter/README.md" COPYONLY)
