# Phone test checklist (Nokia 808)

Before testing, put a few 38 MP photos (30+ MB each), some small photos, a portrait photo taken
with the phone turned, and videos at 360p, 720p and 1080p on the phone.

If anything crashes or freezes, copy `E:\retrogallery_log.txt` off the phone and send it.

## Start and grid
- [ ] The app opens to a dark grid, 4 photos per row, within a couple of seconds.
- [ ] Thumbnails fill in without the grid freezing while you scroll fast.
- [ ] Second start: thumbnails appear at once (cache).
- [ ] Fling scrolling glides and stops smoothly; the scrollbar drag works.
- [ ] Videos show a picture from the video and their length (0.2.7). The log `E:\retrogallery_log.txt` says `thumbs: Thumbnail Manager 0`; anything else means the phone's thumbnail service didn't start and videos keep a film tile.
- [ ] Videos in the Videos album and in the video player's list show the same pictures.
- [ ] After clearing `E:\Data\RetroGallery\thumbs.*`, open the app, leave it on the grid for a minute, then scroll to the bottom: most pictures are already there (background fill, 0.2.7). The log ends with `thumbs: background pass done`.
- [ ] Scrolling stays smooth while the background fill runs.

## Albums, timeline, Recently Deleted
- [ ] Albums lists camera, screenshots and other folders with counts and covers.
- [ ] Opening an album shows only its photos.
- [ ] Recently Deleted lists deleted items; Restore puts a photo back where it was.
- [ ] Album covers look sharp, not blocky; buttons, icons and switches have smooth edges.
- [ ] Albums > Album settings: song covers, music folders and cache folders are hidden at first.
- [ ] Turning "Hide music covers and caches" off brings them back; on hides them again.
- [ ] "Show only albums I pick" hides everything except the albums switched on below.
- [ ] An album's own switch hides or shows just that album, and it stays that way after restarting.

## Viewer
- [ ] Tapping a 38 MP photo shows it at once (blurry for a moment at most), then sharp.
- [ ] Pinch zoom with two fingers, double-tap zoom, pan and fling while zoomed.
- [ ] Swipe left and right to the next photo; pull down closes; pull up opens Details.
- [ ] The strip of small pictures at the bottom scrubs through the album.
- [ ] A photo taken with the phone turned shows the right way up.
- [ ] Details shows date, size, camera, exposure, and "Show all EXIF" (top of Details) opens the full list, with the bars showing or hidden.
- [ ] On a 38 MP photo: zoom all the way in, wait for it to sharpen, then zoom all the way out. The photo shows, never a white box. Repeat a few times.
- [ ] A 38 MP photo taken with the phone turned, zoomed all the way in, is still the right way up.
- [ ] Heart, Share (Bluetooth, messaging), Rename, Hide, Slideshow work.
- [ ] Delete asks first, and the photo appears in Recently Deleted.

## Editor
- [ ] Edit opens in under 2 seconds on a 38 MP photo.
- [ ] Looks, each Adjust dial, Curves and Color change the preview while you drag.
- [ ] Crop: aspect presets, rotate, flip and straighten; corner drags keep the aspect.
- [ ] Press and hold the picture shows the original.
- [ ] Undo and Redo; Cancel asks to discard.
- [ ] Save on a 38 MP photo finishes (progress shows) and a copy appears beside the original.
- [ ] Copy Edits on one photo, Paste Edits on another, then Save.

## Video
- [ ] 360p, 720p and 1080p MP4 files play smoothly with sound; volume keys work.
- [ ] It opens upright like the Videos app: the video on top, the seek bar and buttons under it, the title, then your other videos with a thumbnail, length and size.
- [ ] The seek bar, play/pause and the 10-second back and forward buttons work; left and right keys skip too.
- [ ] Scrolling the list is smooth; tapping another video plays it and highlights it.
- [ ] The full-screen button or a double tap on the video: a wide video turns sideways and fills the screen, a tall one stays upright.
- [ ] In full screen a tap shows and hides the bars, they hide by themselves after 3 seconds, and a double tap switches between the whole picture and filling the screen.
- [ ] Back in full screen returns to the list; Back again returns to the grid. Share shares the video.
- [ ] Volume keys show the volume level; the speaker button mutes and unmutes.
- [ ] An unsupported file shows a clear message, not a crash.

## General
- [ ] Taking a new photo with the camera, then switching back: it shows at the top.
- [ ] No freeze after an hour of use; memory stays steady.
