# Upstream compatibility tracking

SN Chatbox reads parts of other mods and vendors their API headers. Each such point is a **touchpoint** with a **label**.

- `compat/upstream.json` records, per upstream mod, the version the code was built against and, per touchpoint, what
  the code relies on:
  - hashes of upstream headers we vendor (`vendored`);
  - symbols that must still exist (`reads`, `api`): decorator names, StorageUtil keys, script properties, DLL exports,
    JSON fields;
  - file names the DLL detects (`detects`).
- Every repo file that relies on a touchpoint carries its label as a comment tag, `SNC:<LABEL>`, for example
  `SNC:FMR-STORAGE`. Searching for the label finds every place to revisit.
- `compat/check.py` compares a new upstream release against the baseline and lists what changed, by label, with the
  files to revisit.

Upstream ids: `skyrimnet`, `skyrimnet-devkit`, `magelight`, `prismaui`, `fmr`, `uit`.

## When an upstream mod updates

1. Extract the new release into an empty folder. Keep the previous release's folder if you still have it.
2. Run the check (Python 3.9 or later, no packages):

   ```
   python3 -I compat/check.py --upstream fmr=NEW_FOLDER --old fmr=OLD_FOLDER
   ```

   Several `--upstream` options can be given at once. Without `--old`, changed files are reported without a diff.
3. Work through every label that is not `OK`:
   - `CHANGED` on `extends` or `vendored`: re-read the upstream file; for vendored headers copy the new ones in.
   - `SYMBOLS-MISSING`: a name the code uses is gone or renamed. Find the new name upstream, update the tagged files.
   - `MISSING`: the file moved. Fix the glob in `compat/upstream.json` and check again.
4. Rebuild with CI and test in game.
5. Record the new baseline:

   ```
   python3 -I compat/check.py --upstream fmr=NEW_FOLDER --update-baseline --version fmr=1.0.8
   ```

Run `python3 -I compat/check.py` with no options to lint. It checks that every label in the manifest is used in the
repo and every tag in the repo is defined. A new touchpoint needs both a manifest entry and tags in the files that
rely on it.
