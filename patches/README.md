# patches/

One folder per patch: `patch.ini` (manifest), sources, `CMakeLists.txt` (`e1400_add_patch(<id> SOURCES ...)`), and a short
README describing what the original does wrong and how the patch was tested. Create one with
`./scripts/new-patch.ps1 <id>`; see [../docs/patch-authoring.md](../docs/patch-authoring.md).

| Patch | Target | What it fixes |
|---|---|---|
| [netfix](netfix/README.md) | server (host only) | messages split by VPN/Internet connections break the session; buffer overrun on invalid lengths; Nagle delay |
| [crashlog](crashlog/README.md) | game (every PC) | no information after a crash: logs crashes and save games, writes a crash zip to send |
| [harvestfix](harvestfix/README.md) | game (every PC) | crash when a harvest action outlives its character |
