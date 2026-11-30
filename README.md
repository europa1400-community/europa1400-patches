# 🩹 europa1400-patches

Fixes for **Europa 1400: The Guild Gold** (*Die Gilde Gold*) that change no game file and can be removed at any time.

| Patch | For whom | What it fixes |
|---|---|---|
| [Netfix](patches/netfix/README.md) | the player who **hosts** a multiplayer game | lost connections and "out of sync" over VPNs (Radmin, Hamachi, ZeroTier) and the Internet |
| [Crashlog](patches/crashlog/README.md) | everyone | nothing by itself: after a crash it writes one zip file (log and save game) to send with the crash report |
| [Harvestfix](patches/harvestfix/README.md) | everyone | the game crashes minutes to hours after loading a save in which a harvest task lost its character |
| [Gfxfix](package/GFXFIX.txt) | everyone with several monitors | the game always starts on the wrong (last) monitor and cut-off interface graphics; choose the monitor in `gfxfix.ini` (a `d3d8.dll` in the game folder, not a loader patch) |

Works with Gold 2.06, German (GOG, Steam); crashlog and harvestfix also with the English GOG version (Direct3D 8).
Other versions follow.

## Install

**Easiest:** with the [Europa 1400 Manager](https://europa1400-community.github.io/europa1400-manager/):
`patch install netfix` or the *Patches* tab. Everything needed comes along.

**By hand:**

1. Download [`e1400patch.zip`](https://github.com/europa1400-community/europa1400-patches/releases/latest/download/e1400patch.zip)
   and the patches you want, e.g. [`netfix.zip`](https://github.com/europa1400-community/europa1400-patches/releases/latest/download/netfix.zip),
   [`crashlog.zip`](https://github.com/europa1400-community/europa1400-patches/releases/latest/download/crashlog.zip),
   [`harvestfix.zip`](https://github.com/europa1400-community/europa1400-patches/releases/latest/download/harvestfix.zip).
2. Extract them into the game folder (the one with `game.ini`). `e1400patch.zip` brings `dinput8.dll`, which loads the
   game patches; under Wine/Proton add `WINEDLLOVERRIDES="dinput8=n,b"` (Steam: launch options
   `WINEDLLOVERRIDES="dinput8=n,b" %command%`).
3. Run `e1400patch\e1400patch.exe install` from a command prompt in the game folder (needed for netfix).

Check with `e1400patch\e1400patch.exe status`. Remove with `e1400patch\e1400patch.exe uninstall`, then delete the folders
`e1400patch\`, `patches\` and `dinput8.dll`. Problems: [Discord](https://discord.gg/jB9HYY8DpT) or
[issues](https://github.com/europa1400-community/europa1400-patches/issues), with the log
`e1400patch\logs\e1400patch.log`. **After a crash** attach the newest file from `e1400patch\crashes\` to an issue
(it contains your save game, which then becomes public) or send it on Discord. Reproducible crashes are collected in
[cases/](cases/README.md).

---

## How it works

The patch loader (`e1400patch`) puts itself between the game and the game's own components: the game's `game.ini` is
pointed to the loader's `server.dll`, which loads the original server and lets patches hook into it; `dinput8.dll` in the
game folder does the same for the game executable on every PC. Patches declare which game builds they support; the
loader refuses what does not fit your game. Every patch can be switched on and off. Mods will use the same mechanism
later.

## For developers

- [docs/development.md](docs/development.md): setup with VS Code/Cursor, build, tasks, releases
- [docs/architecture.md](docs/architecture.md): loader, shims, targets, patch life cycle, plans for game patches and mods
- [docs/patch-authoring.md](docs/patch-authoring.md): writing a patch
- [docs/builds.md](docs/builds.md): game builds, build tables, supporting a new game version
- [docs/testing.md](docs/testing.md): tests without the game, session replays, game tests
- [docs/legal.md](docs/legal.md): **what may be in this repository** (own code only)

Patches are developed with the help of a community-only decompilation of the game; that decompilation is not part of
this repository, and no code from it is copied here.

## License

MIT, see [LICENSE](LICENSE). MinHook (vendor/minhook) is BSD-2-Clause. The game itself is not included and remains
the property of its rights holders.
