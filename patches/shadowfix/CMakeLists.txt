e1400_add_patch(shadowfix SOURCES shadowfix.c)
configure_file(README.md "${E1400_STAGE}/patches/shadowfix/README.md" COPYONLY)
# Remove the obsolete 0.1.1 helper from reused staging directories.
file(REMOVE "${E1400_STAGE_LOADER}/better-shadows.cmd")
