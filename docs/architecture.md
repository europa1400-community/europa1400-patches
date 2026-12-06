# Architecture

## Goals

- One modular mechanism for every kind of change: server and game executable patches, and eventually a
  modding framework that can load large extensions.
- Non-destructive: no game file is replaced or modified on disk; removing the loader restores the original state.
- Per game build: a patch states which builds it supports; the loader identifies the build and refuses what does not fit.
- Safe failure: an unknown build, a missing symbol or a failing patch leaves the game running unpatched (or without that
  patch), never half patched.

## Game directory layout

```
<game>/
  game.ini                 [Network] Server=e1400patch\server.dll   (set by install, previous value kept)
  Server/server.dll        the untouched original
  e1400patch/
    server.dll             shim for the server (the game loads it as its server DLL)
    e1400patch.dll         loader runtime, shared by all shims
    e1400patch.exe         install / uninstall / status / enable / disable / check
    e1400patch-launch.exe  launch the selected game executable with game patches
    e1400patch.ini         configuration (created from e1400patch.ini.default)
    builds/*.ini           build tables
    logs/e1400patch.log
  patches/<id>/            one folder per patch: patch.ini + <id>.dll (+ data)
  mods/<id>/               the same for mods (kind=mod), later the home of the modding framework's content
```

Installing a patch = extracting its archive into the game directory. Removing it = deleting its folder (or disabling it
in `e1400patch.ini`).

## Components

| Component | Role |
|---|---|
| `src/core` | static library: paths and configuration, INI access, log, SHA-256, PE reading, signatures, IAT lookup, build tables, manifests |
| `src/loader` (`e1400patch.dll`) | runtime: loads enabled patch modules, identifies targets, applies patches, owns hooks (MinHook for functions, IAT slots for imports) |
| `src/launcher` (`e1400patch-launch.exe`) | x86 launch bridge: starts the executable suspended, loads the runtime, explicitly attaches `game`, then resumes |
| `src/shims/server` (`server.dll`) | entry for the server: loads the original and the loader, attaches the target `server`, forwards `Init`/`Exit` |
| `src/cli` (`e1400patch.exe`) | installation and inspection without the manager |
| `include/e1400patch/patch_api.h` | the only interface between loader and patches |
| `tools/replay` (`e1400replay.exe`) | development: replays recorded sessions against loader + patches, byte by byte |

## Targets and shims

A *target* is a module patches can change: `server` (server.dll) and `game` (the executable). A *shim* is the small
entry DLL that gets the loader into the process for a target:

- **server**: `e1400patch\server.dll`, referenced by `game.ini`. Only the hosting game loads the server, so server
  patches only ever run on the host; clients are unaffected.
- **game**: the manager invokes `e1400patch/e1400patch-launch.exe <absolute-executable-path>` when the launch bridge
  is installed. It creates the selected executable suspended, with the game directory as its working directory, injects
  the adjacent `e1400patch.dll`, then calls its `e1400_start_game` remote-thread entry point. This attaches the executable
  through the same `e1400_attach` interface used by the server shim. Initialization happens outside `DllMain`.

The launcher waits for each remote call (up to 30 seconds each) and resumes the main thread only after initialization
succeeds. A bootstrap error terminates the suspended child and returns a nonzero exit status with a diagnostic on stderr;
Play reports the error. Individual incompatible or failing patches retain the loader's usual skip-and-log behavior.
A successful launch returns immediately after resuming the game; the manager can close independently.

The runtime stays loaded for the process lifetime. The server shim loads the same DLL, so a patch targeting both `game`
and `server` has one state. Server detach removes only server hooks; executable hooks survive hosting again. Starting
through a normal game shortcut bypasses game patches, while installed server patches still activate when hosting.

On Windows the manager captures launch errors without opening a console. If Windows requires administrator privileges for
the selected game, the bridge retries through the standard UAC prompt and waits for the elevated launch result. On Linux the
manager converts the executable path with `winepath` and invokes the same x86 launch bridge through Wine using the
inherited Wine environment. Wine runtime compatibility still requires an integration test.

## Patch life cycle

1. First attach: read `e1400patch.ini`, `builds/`, the manifests in `patches/` and `mods/`; drop disabled patches, patches
   for a newer API, missing requirements and conflicts; load the remaining modules.
2. Attach of a target: SHA-256 of the target file -> build table. For every patch that targets it: the build must be
   listed in the manifest and every declared symbol must exist in the shared or patch-local table; then `e1400_patch_apply(api, target)`.
3. The patch queues hooks and API v2 memory edits. After `apply` returns 0, every reservation is revalidated and changes
   commit as one transaction. A callback or activation failure discards or rolls back all changes for this patch/target.
   A rejected mutation poisons a v2 transaction even if its callback ignores the error. Irrecoverable rollback terminates
   the process rather than continuing with partial changes. Target code must be quiescent during attachment.
4. Detach (the game unloads the server DLL): all hooks of the target are removed, `e1400_patch_release` is called, the
   original is unloaded. Hosting again starts from a fresh original.

Function hooks (including displaced instructions and hot-patch areas), import slots and memory edits share a range
ownership registry. Every overlap is rejected; patches needing the same site must coordinate through a common patch.
Dependencies wait for successful application; cycles and unavailable requirements are skipped. See [api-v2.md](api-v2.md)
for the ABI, validation, restart requirements, exact error codes, SDK and dependency limitations.

## Build identification

Builds are identified by the SHA-256 of the file. A build table (`builds/<id>.ini`) names its functions with RVAs and a
signature (FNV-1a of 16 code bytes, relocated address bytes masked). The signatures let `e1400patch check` find known
functions in an unknown build (other language, distribution or patch level) and estimate which patches could work there;
see [builds.md](builds.md).

## Later: modding framework

The framework will be a large patch (or a set of patches) built on this loader: it hooks game systems and exposes its own,
higher-level API to mods in `mods/`. Mods that need more than that API can still ship their own hooks through the patch API.
Data overlays (replacing or adding game files through the game's file system) will be a loader feature with its own
manifest section when needed.
