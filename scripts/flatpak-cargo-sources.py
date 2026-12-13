#!/usr/bin/env python3
"""Writes the flatpak-builder sources that vendor servo/Cargo.lock's crates.

Usage: scripts/flatpak-cargo-sources.py [servo/Cargo.lock] [flatpak/cargo-sources.json]

Flatpak builds have no network, so every crate is a source of its own:
its .crate archive from static.crates.io, checked against the checksum in
Cargo.lock, unpacked into cargo/vendor/<name>-<version>, plus a cargo
config that points crates.io at that directory. Only crates.io packages are
supported (servo/Cargo.lock has no git dependencies); the script fails on
anything else. Rerun it whenever servo/Cargo.lock changes.

Some crates' build scripts run cbindgen on the crate itself, which runs
`cargo metadata` against the Cargo.lock the crate ships; online, cargo would
fetch whatever that lock pins. For the crates matched by NESTED_LOCKS the
script downloads the .crate (checked against Cargo.lock) and vendors the
packages of its own Cargo.lock as well.
"""
import hashlib
import io
import json
import sys
import tarfile
import tomllib
import urllib.request

# Crates whose build script resolves the crate's own Cargo.lock (cbindgen).
NESTED_LOCKS = ("mozjs_",)

lock_path = sys.argv[1] if len(sys.argv) > 1 else "servo/Cargo.lock"
out_path = sys.argv[2] if len(sys.argv) > 2 else "flatpak/cargo-sources.json"
CRATES_IO = "registry+https://github.com/rust-lang/crates.io-index"

with open(lock_path, "rb") as f:
    lock = tomllib.load(f)

def crate_url(name, version):
    return f"https://static.crates.io/crates/{name}/{name}-{version}.crate"


def nested_lock(name, version, checksum):
    """The Cargo.lock inside a .crate, or None."""
    with urllib.request.urlopen(crate_url(name, version)) as r:
        data = r.read()
    if hashlib.sha256(data).hexdigest() != checksum:
        sys.exit(f"{name} {version}: checksum mismatch")
    with tarfile.open(fileobj=io.BytesIO(data), mode="r:gz") as tar:
        try:
            f = tar.extractfile(f"{name}-{version}/Cargo.lock")
        except KeyError:
            return None
        return tomllib.load(f)


packages = {}
for pkg in lock["package"]:
    source = pkg.get("source")
    if source is None:
        continue  # the workspace's own package
    if source != CRATES_IO:
        sys.exit(f"{pkg['name']} {pkg['version']}: unsupported source {source}")
    packages[(pkg["name"], pkg["version"])] = pkg["checksum"]

for (name, version), checksum in sorted(packages.items()):
    if not name.startswith(NESTED_LOCKS):
        continue
    inner = nested_lock(name, version, checksum)
    for pkg in (inner or {}).get("package", []):
        if pkg.get("source") == CRATES_IO:
            packages.setdefault((pkg["name"], pkg["version"]), pkg["checksum"])

sources = []
for (name, version), checksum in sorted(packages.items()):
    dest = f"cargo/vendor/{name}-{version}"
    sources.append({
        "type": "archive",
        "archive-type": "tar-gzip",
        "url": crate_url(name, version),
        "sha256": checksum,
        "dest": dest,
    })
    # Cargo verifies vendored crates against this; an empty file list skips
    # the per-file checks (the archive's sha256 is already checked above).
    sources.append({
        "type": "inline",
        "contents": json.dumps({"package": checksum, "files": {}}),
        "dest": dest,
        "dest-filename": ".cargo-checksum.json",
    })

sources.append({
    "type": "inline",
    "contents": "[source.vendored-sources]\ndirectory = \"cargo/vendor\"\n\n"
                "[source.crates-io]\nreplace-with = \"vendored-sources\"\n",
    "dest": "cargo",
    "dest-filename": "config.toml",
})

with open(out_path, "w") as f:
    json.dump(sources, f, indent=1)
    f.write("\n")
print(f"{out_path}: {(len(sources) - 1) // 2} crates")
