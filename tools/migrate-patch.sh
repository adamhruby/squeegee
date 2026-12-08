#!/usr/bin/env bash
# Move patches saved with Squeegee 2.3.0 back to the plugin slug "Squeegee".
#
# Version 2.3.0 briefly used the slug "squeegee-design". Every other version,
# before and after it, uses "Squeegee". Rack looks modules up by slug, so a patch
# saved with 2.3.0 shows Typo, Blank and Backdrop as missing. This rewrites those
# modules to "Squeegee" and leaves everything else in the patch as it was.
#
#   tools/migrate-patch.sh MyPatch.vcv [more.vcv ...]
#
# Each converted file is kept as <name>.vcv.bak next to it. Close the patch in
# Rack first, or Rack's autosave puts the old slug back.

set -euo pipefail

OLD="squeegee-design"
NEW="Squeegee"

[ $# -gt 0 ] || { sed -n '2,12p' "$0" | sed 's/^# \{0,1\}//'; exit 1; }

# Rewrites the "plugin" field of each module in a patch.json; prints the count.
rewrite() {
  python3 -I - "$1" "$OLD" "$NEW" <<'PY'
import json, sys
path, old, new = sys.argv[1:4]
with open(path, encoding="utf-8") as f:
    patch = json.load(f)
n = 0
for m in patch.get("modules", []):
    if m.get("plugin") == old:
        m["plugin"] = new
        n += 1
if n:
    with open(path, "w", encoding="utf-8") as f:
        json.dump(patch, f, indent=2, ensure_ascii=False)
        f.write("\n")
print(n)
PY
}

for file in "$@"; do
  if [ ! -f "$file" ]; then
    echo "skip: $file (not a file)"; continue
  fi
  work="$(mktemp -d)"
  trap 'rm -rf "$work"' EXIT

  # Rack 2 patches are zstd-compressed tar archives; Rack 1 patches are plain JSON.
  if [ "$(head -c 1 "$file")" = "{" ]; then
    cp "$file" "$work/patch.json"
    n="$(rewrite "$work/patch.json")"
    if [ "$n" -gt 0 ]; then
      cp "$file" "$file.bak"
      cp "$work/patch.json" "$file"
    fi
  else
    tar --zstd -xf "$file" -C "$work"
    n="$(rewrite "$work/patch.json")"
    if [ "$n" -gt 0 ]; then
      cp "$file" "$file.bak"
      out="$(cd "$(dirname "$file")" && pwd)/$(basename "$file").tmp"
      (cd "$work" && tar --zstd -cf "$out" .)
      mv "$out" "$file"
    fi
  fi

  rm -rf "$work"
  trap - EXIT
  if [ "$n" -gt 0 ]; then
    echo "converted: $file ($n modules, original kept as $file.bak)"
  else
    echo "unchanged: $file (no $OLD modules)"
  fi
done
