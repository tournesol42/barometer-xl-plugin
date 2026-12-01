#!/bin/bash
# Barometer XL — install / update the newest build (AU + VST3) into your user plug-in folders.
# Run:  curl -sL https://raw.githubusercontent.com/tournesol42/barometer-xl-plugin/main/install.sh | bash
set -e
REL=$(curl -sL https://api.github.com/repos/tournesol42/barometer-xl-plugin/releases/latest)
NAME=$(printf '%s' "$REL" | grep -m1 '"name"' | cut -d'"' -f4)
TMP=$(mktemp -d)
for KIND in AU VST3; do
  URL=$(printf '%s' "$REL" | grep browser_download_url | grep "Barometer-XL-$KIND.zip" | cut -d'"' -f4)
  [ -z "$URL" ] && { echo "No $KIND download found"; exit 1; }
  curl -sL "$URL" -o "$TMP/$KIND.zip"
  unzip -q -o "$TMP/$KIND.zip" -d "$TMP/$KIND"
done
COMP=~/Library/Audio/Plug-Ins/Components; VST=~/Library/Audio/Plug-Ins/VST3
mkdir -p "$COMP" "$VST"
rm -rf "$COMP/Barometer XL.component" "$VST/Barometer XL.vst3"
mv "$TMP/AU/Barometer XL.component" "$COMP/"
mv "$TMP/VST3/Barometer XL.vst3" "$VST/"
xattr -dr com.apple.quarantine "$COMP/Barometer XL.component" "$VST/Barometer XL.vst3" 2>/dev/null || true
killall -9 AudioComponentRegistrar 2>/dev/null || true   # make macOS re-read the AU
rm -rf "$TMP"
echo "Installed Barometer XL — $NAME. Restart Ableton to load it."
if [ -e "/Library/Audio/Plug-Ins/Components/Barometer XL.component" ]; then
  echo "Note: an older copy is in /Library/Audio/Plug-Ins/Components — remove it once with:"
  echo "  sudo rm -rf \"/Library/Audio/Plug-Ins/Components/Barometer XL.component\""
fi
