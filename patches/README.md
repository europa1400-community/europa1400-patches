# patches/

One folder per patch: `patch.ini` (manifest), sources, `CMakeLists.txt` (`e1400_add_patch(<id> SOURCES ...)`), and a short
README describing what the original does wrong and how the patch was tested. Create one with
`./scripts/new-patch.ps1 <id>`; see [../docs/patch-authoring.md](../docs/patch-authoring.md).

| Patch | Target | What it fixes |
|---|---|---|
| [fadefix](fadefix/README.md) | game (launch bridge) | building-load fades leak slots until the screen fade pool fills and later fade creation crashes |
| [netfix](netfix/README.md) | server (host only) | messages split by VPN/Internet connections break the session; buffer overrun on invalid lengths; Nagle delay |
| [shadowfix](shadowfix/README.md) | game (launch bridge) | coarse room shadow receivers leave large straight-edged gaps near raised geometry |
| [equipfix](equipfix/README.md) | game (launch bridge) | departing workers leave stale weapon controls in Equip and can corrupt the HUD |
