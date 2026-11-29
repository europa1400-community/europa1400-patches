# Extended message filters

Experimental game patch for German Gold 2.06, disabled by default. Adds independent employee-notification options to the original filter dialog, with native scroll arrows and mouse-wheel input.

| Additional option | Messages controlled |
| --- | --- |
| Master deaths | Deaths of hired masters, including fatal accidents and the special alchemist notice |
| Worker injuries (master-managed) | Ordinary, serious and creature injuries in a workplace managed by its master |
| Worker deaths (master-managed) | Accident, annual-update, creature and scripted worker deaths in a workplace managed by its master |
| Worker notices (player-managed) | Worker injuries and deaths when no master is managing the workplace |

Checked means shown. These choices override the original shared accident flag for classified messages. Master injuries and unidentified messages keep the original filter. Other categories are unchanged. All new settings initially inherit the original accident flag; closing the dialog saves independent values to `[notifications]` in `notifications.ini` beside the patch DLL. The former prototype's `prototype.ini` test values are intentionally ignored.

**Multiplayer requires this patch on every participant receiving notifications. Mixed patched/unpatched clients are unsupported**, because private category tags travel through command dispatch. Do not enable it for a mixed-client game.

## Dialog behaviour and interfaces

Retain the original dialog and modal lifecycle. Append four controls to its content window before its first frame and add native arrows to the frame. The original code saves its original controls; the patch reads the added controls before form destruction. Mouse-wheel messages are consumed only over the content area while this dialog is active. Partial wheel movement accumulates, the native scroll function bounds movement, and other input is forwarded.

Static analysis of German Gold 2.06, not runtime verification: `message_filter_panel` (0x5E4CD0) creates nine controls and passes its identity to `ui_pump` (0x5373E0). Content is form window 2. `ui_scrollbar_create` (0x533F40) connects arrows to the content window; `ui_window_scroll_by` (0x46ED00) bounds movement. Form destruction owns its windows and controls. `pump_messages` (0x5356E0) peeks without removing and retrieves via `GetMessageA`, where wheel input is intercepted.

Build-specific interfaces: selected window 0x772514, selected form 0x772534, control-table pointer 0x1015EA0 (stride 0x2F4), window table 0x1015F40 (stride 0x3CC), modal depth 0x774650, modal stack 0x7E35C0 (stride 8). Window x/y/width/height offsets: 4/8/12/16. Control toggle flags: +0x58/+0x5C; font definition: +0x84; label layout parameters: +0x1D4/+0x1DC/+0x1E0. Person slots start at 0x7F4CA0, count 768, stride 0x21C; id +0, kind +2, names +0x30/+0x40, master profession +0x164, workplace +0x16C, management flags +0x1B4. Notification descriptors are 0xF8 bytes with action kind +4 and category +0x58. Interface facts only; no game implementation or assets are distributed.

## Build and validation

`uv run tools/check_repo.py` and `./scripts/build.ps1 -Test` cover repository rules, the wheel accumulator, and synthetic notification tests. The latter exercise all eight text types, argument order, alchemist identity recovery, both posting signatures, one-shot buffer context, independent settings and persistence, original-filter fallback, private-tag normalization, unrelated actions, and registration failure. No game files are used by these tests.

Runtime validation is still required. Install with `scripts/install-dev.ps1`, set `messagefilter=1` in `[patches]` of `e1400patch/e1400patch.ini`, and launch through the patch launcher. In the HUD filter, check scrolling and clipping with arrows and wheel, fractional wheel movement, boundaries, hover outside the list, nested dialogs, Esc/right-click, repeated openings, and resolutions of 800x600 and above. Confirm saved choices survive restart and camera controls do not react to consumed wheel events.

For notification validation, enable master deaths and disable master-managed worker notices, then check master natural/accident/alchemist deaths remain visible while worker injuries/deaths are hidden. Toggle each option independently and repeat with a player-managed workplace, creature employees and scripted worker deaths. Check master injuries still obey the original option. Multiplayer testing needs patched host and clients with different preferences. Verify original notification icons and quick-jumps, disabled/unsupported builds, and the game log. Static coverage is not a claim of in-game verification.

## Notification classification and transport

The four rows control (1) deaths of a hired master, (2) ordinary/serious worker injuries in a master-managed workplace, (3) worker deaths in a master-managed workplace, and (4) worker injuries/deaths in a workplace not managed by a master. Master status is the person's profession byte +0x164, not merely whether a live-master lookup still returns the dying person. The management flag belongs to the building's current master (+0x1B4 bit 0). A master working in a player-managed workplace is still a master. Master injuries and unidentified messages retain the original accident filter. New settings override the original accident bit for classified messages; absent settings inherit that bit for backwards-compatible defaults.

Static audit: all seven immediate uses of category 0x60A in executable code belong to three producers. `person_round_update` posts at 0x4FE784 (creature death, text 0x414A), 0x4FEAA5 and 0x4FEDB3 (employee death, 0x1C51), and **0x4FED5D (alchemist death, 0x4080; missed by guild-gold)**. `accident_result` posts at 0x54984B and 0x549896 after formatting injury 0x1BAE, serious injury 0x1BAF, fatal accident 0x1BB0, creature injury 0x4149 or creature death 0x414A. `HE_KILL_PLAYER_finish` posts at 0x56E536 after text 0x42F4. This covers known original producers of the shared category, not arbitrary future mod messages.

Intercept the ten associated formatting calls with exact two-/three-argument wrappers to capture person/workplace context. Match the resulting buffer at either message-post function and consume context once, using thread-local storage. The alchemist formatter supplies first-name and surname pointers, so recover and validate its person slot from the first-name pointer (+0x30), rather than interpreting it as a person id. No translated message text matching and no wrappers around x87-returning simulation functions are needed.

Classified messages carry private category tags through command dispatch so each receiver can apply its own preferences. Hook `msg_is_filtered` for those tags. Before an allowed message reaches `he_post`, map the tag back to 0x60A in a private copy of its descriptor, preserving the original icon and all other fields. Unknown categories and non-message actions pass through untouched. Multiplayer requires this patch on every participant receiving these tags; mixed patched/unpatched clients are unsupported. Do not enable this experimental patch for mixed-client games.


Call-site signatures are generated by `tools/build_table.py`. Operand hashes in `notification_sites.h` are generated by `tools/edit_hash.py` (offset 1, length 4) against the matching original executable; neither contains original game bytes.

Version 0.1.2 corrects the ineffective 0.1.1 font fix: static analysis of `ui_ctrl_set_color` (0x472900) confirms +0x84 selects the control font definition. Added rows now use 0x55, as the original filter rows do, and restore +0x1D4 to the native layout value 120. Visual confirmation is required after restarting the game.
