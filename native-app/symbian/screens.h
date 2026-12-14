// screens: how the view makes each screen (defined in scr_*.cpp)
#ifndef RG_SCREENS_H
#define RG_SCREENS_H
#include "galview.h"
#include "../core/gtypes.h"

enum { KAlbumVideos = -2, KAlbumFavourites = -3, KAlbumHidden = -4, KAlbumAll = -5 };
enum { ETabPhotos = 0, ETabFavourites, ETabAlbums };

CGalScreen* NewGridScreenL(CGalView& aView, TInt aAlbum, TBool aRoot);   // a KAlbum* or album id
CGalScreen* NewAlbumsScreenL(CGalView& aView);
CGalScreen* NewTrashScreenL(CGalView& aView);
CGalScreen* NewSettingsScreenL(CGalView& aView);     // Albums > Album settings
// the viewer copies the list; aPos = position in it
CGalScreen* NewViewerL(CGalView& aView, const gl::Vec<int>& aList, TInt aPos, TBool aSlideshow = EFalse);
CGalScreen* NewExifScreenL(CGalView& aView, TInt aItem);
CGalScreen* NewEditorL(CGalView& aView, TInt aItem);
CGalScreen* NewVideoScreenL(CGalView& aView, TInt aItem);
#endif
