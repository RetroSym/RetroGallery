// bmputil: CFbsBitmap <-> core pixel images. Bitmaps are EColor16MU (0x00RRGGBB per
// 32-bit word: the same layout as gl::Image), so the core ops run straight on the
// bitmap memory between LockHeap() and UnlockHeap(). Keep those windows short: the
// font and bitmap server waits for them.
#ifndef RG_BMPUTIL_H
#define RG_BMPUTIL_H
#include <fbs.h>
#include "../core/imgops.h"

// new EColor16MU bitmap (leaves on failure)
CFbsBitmap* NewBitmapL(const TSize& aSize, TDisplayMode aMode = EColor16MU);

// a view of a locked EColor16MU bitmap's pixels. Lock first (the heap lock covers
// every bitmap), use, unlock; DataAddress may move between locks.
class TBmpLock
    {
public:
    TBmpLock(CFbsBitmap& aAny) : iBmp(aAny) { iBmp.LockHeap(); }
    ~TBmpLock() { iBmp.UnlockHeap(); }
private:
    CFbsBitmap& iBmp;
    };
gl::Image BmpImage(CFbsBitmap& aBmp);         // call while locked; px NULL when not 16MU
gl::Image565 BmpImage565(CFbsBitmap& aBmp);   // same for EColor64K; px NULL otherwise

// a new bitmap with the EXIF orientation applied (aSrc kept); NULL when aOrient is 1
CFbsBitmap* OrientedCopyL(CFbsBitmap& aSrc, TInt aOrient);
// a new aSize bitmap: aSrc's region aSrcRect scaled (aSrc 32- or 16-bit); leaves
// KErrNotSupported for any other mode instead of returning a blank bitmap
CFbsBitmap* ScaledCopyL(CFbsBitmap& aSrc, const TRect& aSrcRect, const TSize& aSize);
// scale into an existing bitmap (sizes from the bitmaps)
TBool ScaleInto(CFbsBitmap& aSrc, const TRect& aSrcRect, CFbsBitmap& aDst);   // EFalse: not done
// RGB565 thumbnail record -> bitmap of aSide x aSide (scaled when aSide != 96)
CFbsBitmap* ThumbBitmapL(const gl::u16* a565, TInt aSide);
// bitmap -> 96x96 RGB565 record (centre crop)
void MakeThumb(CFbsBitmap& aSrc, gl::u16* aOut);
// fill / copy helpers
void FillBitmap(CFbsBitmap& aBmp, TUint32 aRgb);
#endif
