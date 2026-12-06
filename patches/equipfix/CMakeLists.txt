e1400_add_patch(equipfix SOURCES equipfix.c)
configure_file(README.md "${E1400_STAGE}/patches/equipfix/README.md" COPYONLY)
configure_file(builds/game-de-2.06.ini "${E1400_STAGE}/patches/equipfix/builds/game-de-2.06.ini" COPYONLY)
