#!/bin/sh
# Builds RetroGallery (retrogallery.exe, S60 3.2 SDK, gcce urel) and packs
# dist/RetroGallery-<version>.sis (self-signed, ensymble simplesis, like RetroTube).
# Layout: this repo sits next to symbian-sdk and retrosend/tools in one folder
# (NOKIA below); override SDK / TOOLS / PY / ENS in the environment otherwise.
# Every bldmake/abld run holds /tmp/symbian-build.lock (one toolchain, 7.5 GB RAM).
set -e
cd "$(dirname "$0")"
NOKIA=$(cd ../.. && pwd)
SDK=${SDK:-$NOKIA/symbian-sdk}
TOOLS=${TOOLS:-$NOKIA/retrosend/tools}
PY=${PY:-$TOOLS/mamba/py27/bin/python2}
ENS=${ENS:-$TOOLS/ensymble/src/ensymble.py}
VERSION=$(sed -n 's/^#define RG_VERSION "\([0-9.]*\)".*/\1/p' symbian/app.hrh)
echo "RetroGallery $VERSION"

B=build/fp2
EPOCROOT=$SDK/s60_32/
rel="${EPOCROOT}epoc32/release/gcce/urel"; z="${EPOCROOT}epoc32/data/z"

# Video thumbnails come from the phone's Thumbnail Manager (thumbnailmanager.dll on Belle).
# The 3.2 SDK has no files for it, so its headers and link library are taken from the Belle
# SDK, as belle-gles2-ui does for GLES 2 (added under their own names, nothing replaced).
# Without them (or NOTNM=1) the app builds as before and videos keep a film tile.
BELLE=${BELLE:-$NOKIA/symbian-s60v3-toolchain/belle_sdk/epoc32}
TNM=0
if [ -z "$NOTNM" ] && [ -d "$BELLE/include" ]; then
  H=$(find "$BELLE/include" -name thumbnailmanager.h 2>/dev/null | head -1)
  L="$BELLE/release/armv5/lib/thumbnailmanager.dso"
  [ -n "$H" ] && [ -f "$L" ] && TNM=1
fi

build() {
  rm -rf "$B"; mkdir -p "$B"
  cp -r group symbian core data "$B/"
  rm -f "$rel/retrogallery.exe"
  if [ "$1" = 1 ]; then
    mkdir -p "$B/belle"
    cp "$(dirname "$H")"/thumbnail*.h "$B/belle/"
    for v in "" "{000a0000}"; do
      d="${EPOCROOT}epoc32/release/armv5/lib/thumbnailmanager$v.dso"
      [ -f "$d" ] || cp "$BELLE/release/armv5/lib/thumbnailmanager$v.dso" "$d" 2>/dev/null || cp "$L" "$d"
    done
    printf '\nMACRO           RG_HAVE_TNM\nSYSTEMINCLUDE   ..\\belle\nLIBRARY         thumbnailmanager.lib\n' >>"$B/group/retrogallery.mmp"
  fi
  (
    export EPOCROOT
    export PATH=$SDK/gnupoc-bin:$SDK/csl-gcc/bin:$PATH
    cd "$B/group"
    flock /tmp/symbian-build.lock sh -c 'bldmake bldfiles && abld build -k gcce urel' >../build.log 2>&1
  ) || true
  ! grep -qE "\*\*\*|error:|Error:|undefined reference" "$B/build.log" && [ -f "$rel/retrogallery.exe" ]
}

if [ "$TNM" = 1 ]; then
  echo "Thumbnail Manager: $H"
  if ! build 1; then
    echo "build with the Thumbnail Manager failed (videos would keep a film tile):"
    grep -E "\*\*\*|error|Error|undefined" "$B/build.log" | head -40
    echo "Fix the errors above, or build without it: NOTNM=1 sh native-app/build.sh"
    exit 1
  fi
else
  echo "Thumbnail Manager files not found under BELLE=$BELLE: videos keep a film tile"
  if ! build 0; then
    echo "build failed:"; grep -E "\*\*\*|error|Error|undefined" "$B/build.log" | head -60; exit 1
  fi
fi
mkdir -p "$B/out"
"$SDK/csl-gcc/bin/mifconv" "$B/out/retrogallery_aif.mif" /c32 gfx/retrogallery.svg >"$B/mifconv.log" 2>&1 || { cat "$B/mifconv.log"; exit 1; }
cp "$rel/retrogallery.exe" "$z/resource/apps/retrogallery.rsc" "$z/private/10003a3f/import/apps/retrogallery_reg.rsc" "$B/out/"
echo "retrogallery.exe: $(wc -c <"$B/out/retrogallery.exe") bytes"
sh ./pack_sis.sh "$VERSION"
