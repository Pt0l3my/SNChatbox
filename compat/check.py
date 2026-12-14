#!/usr/bin/env python3
"""Upstream compatibility check.

This repo depends on other mods (SkyrimNet, OStimNet, DeD, Fertility Mode Reloaded, SeverActions, M.A.R.A.S, ...).
compat/upstream.json lists every point where it touches one of them, as a labelled touchpoint, with the facts the
code relies on: hashes of upstream files we replace or mirror, symbols that must still exist (decorators, StorageUtil
keys, script properties, DLL exports, JSON fields), and field lists. Every file in this repo that relies on a
touchpoint carries its label as a comment tag, e.g. "SNX:MARAS-REL-0010", so one search finds the code to revisit.

Usage (run from the repo root, with Python 3.9 or later; no packages needed):

  python3 -I compat/check.py
      Lint only: every label in the manifest is used in the repo, and every tag in the repo is in the manifest.

  python3 -I compat/check.py --upstream maras=PATH [--upstream skyrimnet=PATH ...]
      Check new releases. PATH is the extracted mod archive (any layout: FOMOD folders are searched too).
      Prints each touchpoint as OK, CHANGED, MISSING, SYMBOLS-MISSING or SET-CHANGED, with the repo files tagged
      with its label. Exit code 1 when anything needs attention.

  python3 -I compat/check.py --upstream maras=NEW --old maras=OLD
      Also print a unified diff, old to new, of every upstream text file whose hash changed.

  python3 -I compat/check.py --upstream maras=PATH --update-baseline --version maras=2.12.0
      After reviewing and updating the code: record the new hashes, field lists and version as the baseline.
"""
import argparse
import difflib
import hashlib
import json
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
SKIP_DIRS = {".git", "build", "out", "stage", "vcpkg_installed", "__pycache__"}


def norm_text(data: bytes) -> bytes:
    return data.replace(b"\r\n", b"\n")


def sha256_of(path: str) -> str:
    with open(path, "rb") as f:
        data = f.read()
    if not is_binary(data):
        data = norm_text(data)   # CRLF vs LF is not a change
    return hashlib.sha256(data).hexdigest()


def is_binary(data: bytes) -> bool:
    return b"\0" in data[:8192]


def binary_strings(data: bytes, min_len: int = 4) -> str:
    """ASCII and UTF-16LE printable runs, joined by newlines (like `strings` + `strings -e l`)."""
    ascii_runs = re.findall(rb"[\x20-\x7e]{%d,}" % min_len, data)
    utf16_runs = re.findall(rb"(?:[\x20-\x7e]\x00){%d,}" % min_len, data)
    out = [r.decode("ascii") for r in ascii_runs]
    out += [r.decode("utf-16le") for r in utf16_runs]
    return "\n".join(out)


def glob_regex(pattern: str):
    """'**/' = any folders (or none), '*' = anything within one name, '?' = one character; case-insensitive."""
    pat = pattern.replace("\\", "/").lower()
    out, i = "", 0
    while i < len(pat):
        if pat.startswith("**/", i):
            out += "(?:.*/)?"
            i += 3
        elif pat.startswith("**", i):
            out += ".*"
            i += 2
        elif pat[i] == "*":
            out += "[^/]*"
            i += 1
        elif pat[i] == "?":
            out += "[^/]"
            i += 1
        else:
            out += re.escape(pat[i])
            i += 1
    return re.compile(out)


def find_files(root: str, pattern: str) -> list:
    """Files under root whose path relative to root matches the glob (** matches any depth, case-insensitive)."""
    regex = glob_regex(pattern)
    hits = []
    for dirpath, dirnames, filenames in os.walk(root):
        dirnames[:] = [d for d in dirnames if d not in SKIP_DIRS]
        for name in filenames:
            rel = os.path.relpath(os.path.join(dirpath, name), root).replace("\\", "/")
            if regex.fullmatch(rel.lower()):
                hits.append(os.path.join(dirpath, name))
    return sorted(hits)


def read_blob(path: str) -> str:
    with open(path, "rb") as f:
        data = f.read()
    if is_binary(data):
        return binary_strings(data)
    return norm_text(data).decode("utf-8", errors="replace")


def run_check(check: dict, root: str, old_root, update: bool) -> tuple:
    """Returns (status, details, files). Statuses: OK, CHANGED, MISSING, SYMBOLS-MISSING, SET-CHANGED, NEW-BASELINE."""
    files = find_files(root, check["glob"])
    kind = check["type"]
    if not files:
        return "MISSING", [f"no file matches {check['glob']}"], []
    if kind == "exists":
        return "OK", [], files
    if kind == "sha256":
        if len(files) > 1:
            return "MISSING", [f"{len(files)} files match {check['glob']}; make the glob exact"], files
        digest = sha256_of(files[0])
        base = check.get("sha256", "")
        if update or not base:
            check["sha256"] = digest
            return ("NEW-BASELINE" if base != digest else "OK"), [], files
        if digest == base:
            return "OK", [], files
        details = [f"sha256 {base[:12]}... -> {digest[:12]}..."]
        if old_root:
            olds = find_files(old_root, check["glob"])
            if len(olds) == 1:
                a = read_blob(olds[0]).splitlines()
                b = read_blob(files[0]).splitlines()
                diff = difflib.unified_diff(a, b, "old/" + check["glob"], "new/" + check["glob"], lineterm="", n=2)
                details += ["    " + line for line in diff]
        return "CHANGED", details, files
    blob = "\n".join(read_blob(p) for p in files)
    if kind in ("text-symbols", "binary-symbols"):
        missing = [s for s in check["symbols"] if s not in blob]
        return ("SYMBOLS-MISSING", [f"missing: {', '.join(missing)}"], files) if missing else ("OK", [], files)
    if kind == "regex-set":
        found = sorted(set(re.findall(check["regex"], blob)))
        base = check.get("values")
        if update or base is None:
            check["values"] = found
            return ("NEW-BASELINE" if base != found else "OK"), [], files
        added = sorted(set(found) - set(base))
        removed = sorted(set(base) - set(found))
        if not added and not removed:
            return "OK", [], files
        return "SET-CHANGED", [f"added: {added}", f"removed: {removed}"], files
    return "MISSING", [f"unknown check type {kind}"], files


def repo_tags(repo: str, tag: str) -> dict:
    """label -> sorted repo files carrying "<tag>:<label>"."""
    found = {}
    rx = re.compile(re.escape(tag) + r":([A-Z0-9][A-Z0-9-]+)")
    for dirpath, dirnames, filenames in os.walk(repo):
        dirnames[:] = [d for d in dirnames if d not in SKIP_DIRS]
        for name in filenames:
            path = os.path.join(dirpath, name)
            rel = os.path.relpath(path, repo).replace("\\", "/")
            if rel.startswith("compat/"):
                continue
            try:
                with open(path, "rb") as f:
                    data = f.read()
            except OSError:
                continue
            if is_binary(data):
                continue
            for label in set(rx.findall(data.decode("utf-8", errors="replace"))):
                found.setdefault(label, set()).add(rel)
    return {k: sorted(v) for k, v in found.items()}


def parse_pairs(items) -> dict:
    out = {}
    for item in items or []:
        if "=" not in item:
            sys.exit(f"expected ID=VALUE, got {item!r}")
        k, v = item.split("=", 1)
        out[k.strip()] = v.strip()
    return out


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--manifest", default=os.path.join(HERE, "upstream.json"))
    ap.add_argument("--repo", default=os.path.dirname(HERE))
    ap.add_argument("--upstream", action="append", help="ID=PATH of an extracted upstream release to check")
    ap.add_argument("--old", action="append", help="ID=PATH of the previous release, for diffs of changed files")
    ap.add_argument("--update-baseline", action="store_true", help="record hashes and field lists of --upstream as the baseline")
    ap.add_argument("--version", action="append", help="ID=VERSION to record with --update-baseline")
    args = ap.parse_args()

    with open(args.manifest, encoding="utf-8") as f:
        manifest = json.load(f)
    tag = manifest["tag"]
    upstreams = manifest["upstreams"]
    roots = parse_pairs(args.upstream)
    olds = parse_pairs(args.old)
    versions = parse_pairs(args.version)
    for uid in list(roots) + list(olds) + list(versions):
        if uid not in upstreams:
            sys.exit(f"unknown upstream id {uid!r}; known: {', '.join(sorted(upstreams))}")

    attention = 0
    tags = repo_tags(args.repo, tag)
    labels = [t["label"] for t in manifest["touchpoints"]]
    dupes = sorted({x for x in labels if labels.count(x) > 1})
    unused = sorted(set(labels) - set(tags))
    unknown = sorted(set(tags) - set(labels))
    print(f"lint: {len(labels)} touchpoints, {sum(len(v) for v in tags.values())} tagged file references")
    for label in dupes:
        print(f"  DUPLICATE  {label} is defined twice in the manifest"); attention += 1
    for label in unused:
        print(f"  UNUSED     {label} is in the manifest but no repo file is tagged {tag}:{label}"); attention += 1
    for label in unknown:
        print(f"  UNKNOWN    {tag}:{label} is used in {', '.join(tags[label])} but not defined in the manifest"); attention += 1

    for uid, root in roots.items():
        if not os.path.isdir(root):
            sys.exit(f"{uid}: {root} is not a folder")
        up = upstreams[uid]
        print(f"\n{up['name']} ({uid}): baseline {up.get('version', '?')}")
        for tp in manifest["touchpoints"]:
            if tp["upstream"] != uid:
                continue
            worst = "OK"
            lines = []
            for check in tp["checks"]:
                status, details, _ = run_check(check, root, olds.get(uid), args.update_baseline)
                if status not in ("OK", "NEW-BASELINE"):
                    worst = status
                elif status == "NEW-BASELINE" and worst == "OK":
                    worst = status
                if status != "OK":
                    lines.append(f"      [{check['type']}] {check['glob']}: {status}")
                    lines += ["      " + d for d in details]
            if worst not in ("OK", "NEW-BASELINE"):
                attention += 1
            print(f"  {worst:<16}{tp['label']}  ({tp['kind']}) {tp['summary']}")
            for line in lines:
                print(line)
            if worst not in ("OK", "NEW-BASELINE"):
                for path in tags.get(tp["label"], []):
                    print(f"      revisit: {path}")
        if args.update_baseline and uid in versions:
            up["version"] = versions[uid]

    if args.update_baseline and roots:
        with open(args.manifest, "w", encoding="utf-8", newline="\n") as f:
            json.dump(manifest, f, indent=2)
            f.write("\n")
        print(f"\nbaseline written to {os.path.relpath(args.manifest, args.repo)}")
    print(f"\n{'nothing needs attention' if not attention else f'{attention} item(s) need attention'}")
    return 1 if attention and not args.update_baseline else 0


if __name__ == "__main__":
    sys.exit(main())
