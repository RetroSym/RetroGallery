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
rm -rf "$B"; mkdir -p "$B"
cp -r group symbian core data "$B/"
EPOCROOT=$SDK/s60_32/
(
  export EPOCROOT
  export PATH=$SDK/gnupoc-bin:$SDK/csl-gcc/bin:$PATH
  cd "$B/group"
  flock /tmp/symbian-build.lock sh -c 'bldmake bldfiles && abld build -k gcce urel' >../build.log 2>&1
) || true
rel="${EPOCROOT}epoc32/release/gcce/urel"; z="${EPOCROOT}epoc32/data/z"
if grep -qE "\*\*\*|error:|Error:|undefined reference" "$B/build.log" || [ ! -f "$rel/retrogallery.exe" ]; then
  echo "build failed:"; grep -E "\*\*\*|error|Error|undefined" "$B/build.log" | head -60; exit 1
fi
mkdir -p "$B/out"
"$SDK/csl-gcc/bin/mifconv" "$B/out/retrogallery_aif.mif" /c32 gfx/retrogallery.svg >"$B/mifconv.log" 2>&1 || { cat "$B/mifconv.log"; exit 1; }
cp "$rel/retrogallery.exe" "$z/resource/apps/retrogallery.rsc" "$z/private/10003a3f/import/apps/retrogallery_reg.rsc" "$B/out/"
echo "retrogallery.exe: $(wc -c <"$B/out/retrogallery.exe") bytes"
sh ./pack_sis.sh "$VERSION"
