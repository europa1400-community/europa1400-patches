# cases/: reproducible bug reports

One folder per reported bug that a save game reproduces: the save game, the logs that came with the report and a README
that says what happens, on which build, and which patch fixes it. Cases are the test material for game patches: a fix
is done when its case no longer crashes.

| Case | Build | What happens | Fixed by |
|---|---|---|---|
| [C001](C001-harvest-crash-after-loading/README.md) | DE 2.06 Steam, D3D8 | crash 1 to 2 game hours after loading | [harvestfix](../patches/harvestfix/README.md) |
| [C002](C002-harvest-crash-right-after-loading/README.md) | DE 2.06 Steam, D3D8 | crash almost immediately after loading | [harvestfix](../patches/harvestfix/README.md) (same cause; not yet run) |

## Submitting a case

Save games and logs may be submitted here (a pull request, or attached to an issue, from which a maintainer makes the
case). **Submitters are responsible for the data they submit.** Before you submit:

- Only your own save games, or ones whose owner agreed to publish them.
- Logs: the crash zip of the crashlog patch (`e1400patch\crashes\`) has paths, user and computer names replaced
  already. Check any other log for user names, paths, IP addresses and e-mail addresses and replace them.
- Save games contain what was chosen in the game (character and dynasty names, slot names). Rename them in the game or
  accept that they become public.
- No game files (executables, DLLs, game data) and no session recordings (`*.e1rec`); see [../docs/legal.md](../docs/legal.md).

## Folder layout

```
cases/C<nnn>-<short-name>/
  README.md        symptom, build, source (nickname), save game hash, how to reproduce, analysis, fix, test results
  <save>.SAV       the save game as the game wrote it (gzip)
  logs/*.log       logs of the report and of test runs, anonymised
```

Load a case save by copying it into `<game>\resources\gamedata\Saves\` (keep a copy of your own saves); the case
README says under which name. `tools/check_repo.py` allows `.sav` files up to 8 MB in this folder only.
