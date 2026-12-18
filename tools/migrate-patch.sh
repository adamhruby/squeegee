#!/usr/bin/env bash
# Bring old patches up to date with Squeegee's current plugin slug and module names.
#
# Rack looks modules up by plugin slug and module slug, so these patches show modules
# as missing:
#   - saved with Squeegee 2.3.0, which briefly used the plugin slug "squeegee-design"
#   - saved with the controller beta, a separate plugin with its own slug
#   - saved with the controller modules under their earlier names (the first Squeegee 2.4.0 build)
# This rewrites those modules to the plugin "Squeegee" and the Gamepad module names,
# and leaves everything else in the patch as it was.
#
#   tools/migrate-patch.sh MyPatch.vcv [more.vcv ...]
#
# Each converted file is kept as <name>.vcv.bak next to it. Close the patch in
# Rack first, or Rack's autosave puts the old names back.

set -euo pipefail

# Old plugin slugs and old module slugs. These strings only match what old patches
# contain; the modules themselves no longer use them.
OLD="squeegee-design,DualSense"  # comma-separated plugin slugs
NEW="Squeegee"
MODELS="DualSense:Gamepad,DualSenseGates:GamepadGates,DualSenseFeedback:GamepadFeedback,DualSenseGyro:GamepadGyro"

[ $# -gt 0 ] || { sed -n '2,15p' "$0" | sed 's/^# \{0,1\}//'; exit 1; }

# Rewrites the "plugin" and "model" fields of each module in a patch.json; prints the count.
rewrite() {
  python3 -I - "$1" "$OLD" "$NEW" "$MODELS" <<'PY'
import json, sys
path, old, new, models = sys.argv[1:5]
old = old.split(",")
models = dict(pair.split(":") for pair in models.split(","))
with open(path, encoding="utf-8") as f:
    patch = json.load(f)
n = 0
for m in patch.get("modules", []):
    changed = False
    if m.get("plugin") in old:
        m["plugin"] = new
        changed = True
    if m.get("plugin") == new and m.get("model") in models:
        m["model"] = models[m["model"]]
        changed = True
    n += changed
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
    echo "unchanged: $file (nothing to convert)"
  fi
done
