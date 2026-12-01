#!/usr/bin/env bash
# Roblox watch: compares Roblox's current release with what Noirstrap's installer expects.
# Runs on GitHub every few hours (.github/workflows/roblox-watch.yml); nothing runs on anyone's PC.
#
# Writes to $OUT (default ./watch-out):
#   version   - Roblox's current version (version-xxxxxxxx)
#   status    - "ok" or "problem"
#   message   - the text for the Discord message / issue
#   title     - issue title (only when there's a problem)
set -u
OUT="${OUT:-watch-out}"
mkdir -p "$OUT"
INSTALLER="${INSTALLER:-Noirstrap/src/Installer.cpp}"
problems=()
notes=()

# 1. Roblox's current version (the same request Noirstrap makes)
body=$(curl -fsS --max-time 30 "https://clientsettings.roblox.com/v2/client-version/WindowsPlayer" || true)
version=$(printf '%s' "$body" | grep -o '"clientVersionUpload" *: *"[^"]*"' | sed 's/.*"\([^"]*\)"$/\1/')
if [ -z "$version" ]; then
  problems+=("Roblox's version check didn't answer the way Noirstrap expects (no clientVersionUpload). Installs and Roblox updates would fail.")
  version="unknown"
fi
echo "$version" > "$OUT/version"

# 2. the package list for that version
known=$(grep -o '{"[^"]*\.zip"' "$INSTALLER" | sed 's/{"//; s/"$//' | sort -u)
if [ "$version" != "unknown" ]; then
  if [ -n "${MANIFEST_FILE:-}" ]; then manifest=$(tr -d '\r' < "$MANIFEST_FILE")   # test: a made-up package list
  else manifest=$(curl -fsS --max-time 30 "https://setup.rbxcdn.com/$version-rbxPkgManifest.txt" | tr -d '\r' || true); fi
  if [ -z "$manifest" ]; then
    problems+=("Couldn't download the package list for $version from setup.rbxcdn.com. Roblox may have moved its downloads.")
  elif [ "$(printf '%s\n' "$manifest" | head -1)" != "v0" ]; then
    problems+=("The package list for $version starts with \"$(printf '%s\n' "$manifest" | head -1)\" instead of \"v0\". Roblox changed its format; Noirstrap can't read it.")
  else
    # after "v0": name, md5, compressed size, size, repeating
    pkgs=$(printf '%s\n' "$manifest" | tail -n +2 | awk 'NR % 4 == 1 && /\.zip$/' | sort -u)   # Noirstrap only uses the .zip packages
    count=$(printf '%s\n' "$pkgs" | grep -c .)
    newp=$(comm -13 <(printf '%s\n' "$known") <(printf '%s\n' "$pkgs"))
    gone=$(comm -23 <(printf '%s\n' "$known") <(printf '%s\n' "$pkgs"))
    for p in $newp; do
      low=$(printf '%s' "$p" | tr 'A-Z' 'a-z'); stem="${p%.zip}"
      case "$low" in
        content-platform-*.zip) problems+=("New package $p. Noirstrap guesses PlatformContent/pc/${stem#content-platform-}/ from its name. Check it, then add it to the list in Installer.cpp.") ;;
        extracontent-*.zip)      problems+=("New package $p. Noirstrap guesses ExtraContent/${stem#extracontent-}/ from its name. Check it, then add it to the list in Installer.cpp.") ;;
        content-*.zip)           problems+=("New package $p. Noirstrap guesses content/${stem#content-}/ from its name. Check it, then add it to the list in Installer.cpp.") ;;
        *)                       problems+=("New package $p that doesn't follow Roblox's naming, so Noirstrap skips it. If Roblox needs it, installs will be broken until Installer.cpp knows where it goes.") ;;
      esac
    done
    for p in $gone; do
      case "$p" in
        RobloxApp.zip) problems+=("RobloxApp.zip (the game itself) is gone from the package list. Installs will fail; the fallback to another Roblox install kicks in.") ;;
        WebView2RuntimeInstaller.zip|WebView2.zip) notes+=("$p isn't in this release (that's normal sometimes).") ;;
        *) notes+=("$p isn't in this release any more. Harmless, it's just skipped.") ;;
      esac
    done
  fi
fi

if [ ${#problems[@]} -gt 0 ]; then
  echo problem > "$OUT/status"
  {
    echo "Roblox ($version) changed something Noirstrap depends on:"
    for p in "${problems[@]}"; do echo "- $p"; done
    for n in "${notes[@]}"; do echo "- (fyi) $n"; done
  } > "$OUT/message"
  # one issue per distinct problem set, so the same thing isn't reported again on every run
  key=$(printf '%s\n' "${problems[@]}" | sed "s/$version/VERSION/g" | sha1sum | cut -c1-8)
  echo "Roblox watch: Noirstrap needs a look ($key)" > "$OUT/title"
else
  echo ok > "$OUT/status"
  {
    echo "Roblox updated to $version. Noirstrap knows all ${count:-?} of its packages, nothing to do."
    for n in "${notes[@]}"; do echo "- (fyi) $n"; done
  } > "$OUT/message"
fi
cat "$OUT/message"
