# RetroGallery

A fast, dark-themed photo and video gallery for the Nokia 808 PureView (Symbian Belle, 360x640 touch).

- Grid with 4 photos per row, a timeline and albums by folder, with smooth scrolling and a thumbnail cache on disk.
- Photo viewer with pinch and double-tap zoom, pan, swipe to the next photo, pull down to close, a strip of small pictures, slideshow, favourites, rename, hide and share.
- Details panel with the camera, exposure, lens, location and a "Show all EXIF" screen.
- Delete goes to Recently Deleted for 30 days, with restore.
- Photo editor: looks, 11 adjustment dials, crop with aspect presets, rotate, flip and straighten, curves per channel, colour mix by hue band, undo and redo, copy and paste edits. Saving writes a copy beside the original and never changes it.
- Video player for the formats the phone's own decoders play.

The code is in `native-app/`: `core/` is portable C++ tested on a PC, `symbian/` is the phone UI.

## Build on the PC

See `native-app/BUILD.md`. The phone test checklist is `native-app/TEST.md`.
