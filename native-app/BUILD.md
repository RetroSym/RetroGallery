# Building RetroGallery

Needs the same setup as RetroTube: the S60 3rd Edition FP2 (3.2) SDK with GCCE, mifconv,
Python 2.7 and ensymble, with this folder next to `symbian-sdk` and `retrosend/tools`.
Paths can be overridden with SDK, TOOLS, PY and ENS in the environment.

1. Run the PC tests of the portable core (any Linux or WSL box with g++):

       sh native-app/tests/run.sh

   It should end with `ALL PASS`.

2. Build and pack. Video thumbnails use the phone's Thumbnail Manager, whose headers and
   `thumbnailmanager.dso` come from the Belle SDK (`BELLE`, default
   `symbian-s60v3-toolchain/belle_sdk/epoc32`, as for belle-gles2-ui). They are copied into the
   build folder and the 3.2 SDK's lib folder under their own names. Without them, or with
   `NOTNM=1`, the app builds as before and videos keep a film tile.

       sh native-app/build.sh

   This copies the sources to `build/fp2`, runs `bldmake bldfiles` and `abld build -k gcce urel`,
   makes the icon with mifconv and packs `dist/RetroGallery-<version>.sis`, self-signed
   with a key made once in `cert/`.

3. If the build fails, the first errors are printed and the full log is `build/fp2/build.log`.

The app UID is 0xE7A3D50A (RetroTube is 0xE7A3D509). The version is `RG_VERSION` in `symbian/app.hrh`.

## Install

Copy the .sis to the phone (for example `E:\Install\`), open it in the file manager and install to the memory card.
The app shows as RetroGallery in the menu. Its log is `E:\retrogallery_log.txt`, and its cache and settings
are in `E:\Data\RetroGallery\`.
