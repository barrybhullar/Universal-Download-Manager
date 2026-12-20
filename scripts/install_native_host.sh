#!/bin/bash
set -euo pipefail

HOST_NAME="com.sirradudes.udm.host"
HOST_BIN="/Applications/Universal Download Manager.app/Contents/MacOS/udm_native_host"
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
REPO_ROOT="$(cd "$SCRIPT_DIR/.." && pwd)"
EXT_DIR="$REPO_ROOT/extension"
EXTRA_EXT_ID="${1:-${EXT_ID:-}}"

python3 - "$HOST_NAME" "$HOST_BIN" "$EXT_DIR" "$EXTRA_EXT_ID" <<'PYEOF'
import glob
import hashlib
import json
import os
import sys

host_name, host_bin, ext_dir, extra_ext_id = sys.argv[1], sys.argv[2], sys.argv[3], sys.argv[4].strip()
home = os.path.expanduser("~")

browser_bases = [
    os.path.join(home, "Library/Application Support/Google/Chrome"),
    os.path.join(home, "Library/Application Support/BraveSoftware/Brave-Browser"),
    os.path.join(home, "Library/Application Support/Microsoft Edge"),
    os.path.join(home, "Library/Application Support/Chromium"),
    os.path.join(home, "Library/Application Support/Vivaldi"),
    os.path.join(home, "Library/Application Support/com.operasoftware.Opera"),
]

found_ids = set()
if extra_ext_id:
    found_ids.add(extra_ext_id)

# Deterministic unpacked extension ID from realpath (works even when macOS TCC blocks reading Preferences)
if os.path.isdir(ext_dir):
    real_ext = os.path.realpath(ext_dir)
    digest = hashlib.sha256(real_ext.encode("utf-8")).hexdigest()[:32]
    unpacked_id = "".join(chr(ord("a") + int(c, 16)) for c in digest)
    found_ids.add(unpacked_id)

for base in browser_bases:
    if not os.path.isdir(base):
        continue
    for pref_path in glob.glob(os.path.join(base, "*", "Preferences")):
        try:
            with open(pref_path, "r", encoding="utf-8", errors="ignore") as f:
                data = json.load(f)
            settings = data.get("extensions", {}).get("settings", {})
            for ext_id, meta in settings.items():
                if not isinstance(meta, dict):
                    continue
                manifest = meta.get("manifest") or {}
                name = str(manifest.get("name", ""))
                path = str(meta.get("path", ""))
                if "UDM - Universal Download Manager" in name or path.endswith("/UDM/extension"):
                    found_ids.add(ext_id)
        except Exception:
            pass

allowed_origins = [f"chrome-extension://{eid}/" for eid in sorted(found_ids)]
manifest_obj = {
    "name": host_name,
    "description": "Universal Download Manager Native Messaging Host (Auto-Launch)",
    "path": host_bin,
    "type": "stdio",
    "allowed_origins": allowed_origins,
}

installed_count = 0
for base in browser_bases:
    if not os.path.isdir(base):
        continue
    nm_dir = os.path.join(base, "NativeMessagingHosts")
    os.makedirs(nm_dir, exist_ok=True)
    out_path = os.path.join(nm_dir, f"{host_name}.json")
    with open(out_path, "w", encoding="utf-8") as f:
        json.dump(manifest_obj, f, indent=2)
    print(f"[NativeHost] Installed {out_path} for origins: {', '.join(allowed_origins)}")
    installed_count += 1

if installed_count == 0:
    print("[NativeHost] No Chromium-based browser directory found in ~/Library/Application Support.")

# Install Firefox (Mozilla) Native Messaging Host manifest
firefox_base = os.path.join(home, "Library/Application Support/Mozilla")
if os.path.isdir(firefox_base):
    ff_nm_dir = os.path.join(firefox_base, "NativeMessagingHosts")
    os.makedirs(ff_nm_dir, exist_ok=True)
    ff_manifest = {
        "name": host_name,
        "description": "Universal Download Manager Native Messaging Host (Auto-Launch)",
        "path": host_bin,
        "type": "stdio",
        "allowed_extensions": ["udm@sirradudes.com"],
    }
    ff_out = os.path.join(ff_nm_dir, f"{host_name}.json")
    with open(ff_out, "w", encoding="utf-8") as f:
        json.dump(ff_manifest, f, indent=2)
    print(f"[NativeHost] Installed Firefox host: {ff_out}")
PYEOF
