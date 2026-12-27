# RetroGallery

A fast, dark-themed photo and video gallery for the Nokia 808 PureView (Symbian Belle, 360x640 touch).

- Grid with 4 photos per row, a timeline and albums by folder, with smooth scrolling and a thumbnail cache on disk.
- Photo viewer with pinch and double-tap zoom, pan, swipe to the next photo, pull down to close, a strip of small pictures, slideshow, favourites, rename, hide and share.
- Details panel with the camera, exposure, lens, location and a "Show all EXIF" screen.
- Delete goes to Recently Deleted for 30 days, with restore. Recently Deleted is a thumbnail grid like the main one, with the days left on each picture.
- New photos show within a few seconds of opening the app, and coming back from another app is instant.
- Photo editor: looks, 11 adjustment dials, crop with aspect presets, rotate, flip and straighten, curves per channel, colour mix by hue band, undo and redo, copy and paste edits. Saving writes a copy beside the original and never changes it.
- Video player for the formats the phone's own decoders play. Videos show a picture from the video and their length, made by the phone's own thumbnail service (the one the stock Photos app uses).
- Thumbnails are made two at a time, and while you aren't scrolling the rest of the library is filled in the background, so later scrolling is instant.

## Install

Needs a Nokia 808 PureView. Open `RetroGallery-<version>.sis` from the [releases](https://github.com/RetroSym/RetroGallery/releases) on the phone (allow installs of all software; it is self-signed). The 808 refuses silent installs from a PC.

## Code

The code is in `native-app/`: `core/` is portable C++ tested on a PC (also published on its own as [gallery-core-cpp](https://github.com/RetroSym/gallery-core-cpp)), `symbian/` is the phone UI.

## Build on the PC

See `native-app/BUILD.md`. The phone test checklist is `native-app/TEST.md`.
