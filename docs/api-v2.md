# Patch API v2 contract

API v2 adds `edit_memory` and `result_string` to the unchanged API v1 prefix. Native modules are trusted code running
with the game's privileges; the API coordinates supported changes, but does not sandbox DLLs or undo arbitrary mod code.
Everything loaded in the game must be x86 and use the static CRT. Set the manifest's `api=2` when using these additions.
An API v1 loader rejects such a manifest before loading the module. A v2 loader continues accepting v1 modules.

## ABI and ownership

Use the shipped C header. Export callbacks with C linkage and `__cdecl`; keep each detour's original game calling
convention. Never reorder the API struct or assume its current total size is permanent. Check `api_version` and that
`struct_size` reaches the last function pointer you use. `E1400_PATCH_API_V1_SIZE` is the immutable v1 prefix size.
A module that only needs API v1 should check that prefix size rather than `sizeof(E1400PatchApi)` from the newest SDK,
so rebuilding it does not accidentally require a newer runtime. New request structures have a `uint32_t struct_size`; larger requests with the known prefix are accepted, smaller ones
are rejected. `flags` must currently be zero. The loader copies replacement bytes during `edit_memory`, so a local
replacement buffer may go out of scope afterwards. Original bytes are captured only from the player's process.

Returned result strings are static English diagnostics, valid for the runtime's lifetime. They are not translated UI
messages. The enum values in `patch_api.h` are stable; success is zero, failure is negative. V1 hook functions retain their
zero/nonzero result contract. The settings string lifetime remains the existing eight-entry per-thread ring contract.

## Declaring and validating an edit

An `E1400MemoryEdit` specifies the target, a manifest-declared symbol, an offset, a byte length, an expected FNV-1a hash,
and replacement data. The range must be nonempty and wholly within the symbol's 16-byte verification window. It must be
backed by file bytes in the target PE image. Edits to relocation bytes and the import address table are rejected; use
an appropriate function or import hook instead. Use this API for static code/constant changes, not mutable game state.

Build tables bind symbols to an exact file SHA-256, RVA and relocation-masked signature. Live symbol verification now
checks that signature. It accounts for loader-owned changes only while their live bytes match the loader's recorded
installed bytes; unexpected modifications reject verification. This permits disjoint edits within the same symbol
window. The expected edit hash checks the exact, unmasked original edit bytes. Do not compute this expected value from
live memory inside a mod: that would accept an unexpected preimage and defeat validation.

For sites deeper in a function, the symbol list accepts `alias=function+0xoffset`. Generate a dedicated patch-site symbol
rather than allowing an unbounded edit offset. Offsets must be reviewed independently for every supported executable
build. Only interface knowledge and hashes are published, never original game bytes. Generate the edit hash locally:

```text
python tools/edit_hash.py --file <original-exe> --table builds/<build>.ini --symbol <site> --offset 1 --length 4
```

The utility verifies the file and symbol before printing a hash. It needs the player's original file, not the private
decompilation repository. Use per-build constants if supported builds have different original edit bytes. Declaring one
build supported does not establish compatibility with another edition, language, distribution or renderer.

## Transactions and conflicts

Mutation APIs are registration-only and must run on the apply thread, for the current target, inside
`e1400_patch_apply`. They cannot be called from DLL initialization, another thread, a detour or `release`. Query APIs
remain available as documented. The loader does not make queued edits or hooks visible until `apply` returns zero.

For a v2 manifest, any rejected mutation on the apply thread poisons the transaction even if the patch ignores the
error and returns zero. A v1 manifest keeps its historical ability to handle optional hook registration failures.
All reservations are rechecked immediately before the first write. Activation failures roll back this patch's changes
in reverse registration order, retaining previously committed independent patches. Page protections are restored per
page (including cross-page edits), and writes have checked instruction-cache flushes. If rollback or protection recovery
cannot restore a safe state, the process terminates with a logged fatal diagnostic instead of continuing half patched.

Function hooks reserve the displaced instruction span and any MinHook hot-patch area; import hooks reserve their pointer
slot; edits reserve their exact bytes. All share an ownership registry. Every overlap is rejected, including overlaps
within one patch and identical replacements from two mods. There is no hook chaining or shared edit ownership. Mods
needing the same site should use a common dependency. The planner adapter is tied to the pinned MinHook revision and
must be retested when upgrading that dependency. General mid-function hooks are not part of API v2.

These transactions require a quiescent target: the game main thread is suspended at game attach, and server attach is
before the original server's Init exposes its code. Mods must not start work that executes target code during apply.
This is failure rollback at an attachment boundary, not atomic visibility to arbitrary concurrently running game code.
Callers embedding the loader must provide the same quiescence and ensure no callbacks are in flight at server detach.

## Lifecycle and dependencies

Enabling or disabling game mods takes effect after restarting the game. There is no live unloading API. Server changes
are restored on detach and registered anew on the next hosted game; game changes remain until process exit. Keep state
per target. Never let server cleanup invalidate pointers or state used by executable hooks. Failed apply/commit does
not call the optional `release` callback: keep apply limited to registration and locally cleaned preparation. The loader
retains mod DLLs for the process lifetime; cleanup is not a signal that their code can be unloaded safely.

A dependency is ready only after it successfully applies. Same-target dependencies run first regardless of numeric
`order`; a failed or incompatible requirement prevents the dependent from applying. Cycles are skipped with diagnostics.
A requirement belonging only to a different target must already be applied (game before server is possible, a future
server attachment cannot satisfy a startup game dependency). API v2 retains ID-only dependency syntax; version ranges
and semantic compatibility remain a future catalogue/API extension. Game and server attachments are separate transactions.

## Building an independent mod

The loader release includes this contract, the public header, hash tools, and `sdk/examples/memory-edit`. The example
is a template: replace the example build/site in its manifest and supply `EDIT_EXPECTED_HASH` from the hash utility.
From an MSVC x86 developer prompt in the SDK directory:

```text
cl /nologo /LD /MT /I include /DEDIT_EXPECTED_HASH=<hash> examples/memory-edit/memory_edit.c /link /OUT:memory_edit.dll
```

Package the DLL, manifest and your own data under `patches/memory_edit/` (kind=patch) or `mods/<id>/` (kind=mod). Declare
the loader dependency in the manager catalogue and restrict availability to tested builds. Release metadata includes
the loader's API level and each module's requested API level. The manager installs packages and invokes the launch
bridge; the runtime remains the authority on build support and application failures. Runtime results currently go to
`e1400patch/logs/e1400patch.log`; structured result presentation in the manager is a separate extension.

Before publishing, test successful application, disabled/unsupported builds, overlaps, rollback, and repeated server
attachments where applicable. Keep original code, data and recordings out of public packages. See the repository's
legal, patch-authoring and testing guides for the existing project rules.
