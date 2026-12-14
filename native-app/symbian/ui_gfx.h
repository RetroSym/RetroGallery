// ui_gfx: theme colours, font cache, painter over CFbsBitGc, vector icons.
// From RetroTube's painter, with RetroGallery's dark theme and gallery icons.
// Font sizes in pixels, y = top of the text line.
#ifndef UI_GFX_H
#define UI_GFX_H
#include <e32base.h>
#include <gdi.h>
#include <fbs.h>
#include <bitdev.h>
#include <bitstd.h>

// ---- theme (0xRRGGBB): dark, photos edge to edge
const TUint32 KUiBg    = 0x000000;
const TUint32 KUiBar   = 0x141414;
const TUint32 KUiChip  = 0x2A2A2A;
const TUint32 KUiMini  = 0x1E1E1E;
const TUint32 KUiCard  = 0x1C1C1E;
const TUint32 KUiCard2 = 0x2C2C2E;
const TUint32 KUiLine  = 0x2C2C2E;
const TUint32 KUiFg    = 0xFFFFFF;
const TUint32 KUiSub   = 0xAEAEB2;
const TUint32 KUiDim   = 0x6E6E73;
const TUint32 KUiAcc   = 0x3D8BFF;
const TUint32 KUiErr   = 0xFF453A;
const TUint32 KUiTint  = 0x1A2A44;
const TUint32 KUiCell  = 0x1C1C1E;      // empty grid cell while its thumbnail loads

inline TRgb UiRgb(TUint32 c) { return TRgb((c >> 16) & 255, (c >> 8) & 255, c & 255); }
TUint32 UiBlend(TUint32 c1, TUint32 c2, TInt aPermille);   // c1*(1-a)+c2*a, a in 1/1000
TUint32 UiScale(TUint32 c, TInt aPermille);

enum TUiIcon
    {
    EIcNone = 0, EIcPlay, EIcPause, EIcNext, EIcPrev, EIcSearch, EIcBack, EIcDown,
    EIcGear, EIcPerson, EIcMore, EIcHomeO, EIcExploreO, EIcLibraryO, EIcHeart, EIcHeartOn,
    EIcQueue, EIcShuffle, EIcPlus, EIcMinus, EIcRepeat, EIcRepeat1, EIcThumbUp, EIcThumbUpOn,
    EIcThumbDown, EIcClose, EIcLogo, EIcVideo, EIcLibrary, EIcDl,
    // gallery
    EIcPhotos, EIcAlbums, EIcShare, EIcTrash, EIcEdit, EIcInfo, EIcCheck, EIcUndo, EIcRedo,
    EIcRotate, EIcCrop, EIcHidden, EIcClock, EIcCopy, EIcPaste, EIcSun, EIcCurves, EIcLooks,
    EIcRestore, EIcSlideshow, EIcFolder, EIcCamera, EIcFlip, EIcExport
    };

namespace gl { class AaPath; }

// Fonts by (pixel size, bold), fetched once from a bitmap device.
class CUiFonts : public CBase
    {
public:
    static CUiFonts* NewL(CFbsBitmapDevice* aDevice);
    ~CUiFonts();
    CFont* Font(TInt aPx, TBool aBold);
private:
    enum { KMax = 24 };
    CFbsBitmapDevice* iDev;     // not owned (must outlive fonts)
    TFontSpec iBase;
    TInt iCount;
    TInt iPx[KMax];
    TBool iBold[KMax];
    CFont* iFont[KMax];
    };

class TUiPainter
    {
public:
    TUiPainter(CFbsBitGc& aGc, CUiFonts& aFonts, TInt aW);
    TInt U(TInt v) const { return v * iW / 360; }
    // The bitmap the gc draws into (EColor16MU): round shapes, lines and icons
    // are then drawn with smooth (anti-aliased) edges. Without it they fall
    // back to the gc's hard-edged shapes.
    void SetTarget(CFbsBitmap* aBmp) { iTarget = aBmp; }
    // origin and clipping for both the gc and the smooth shapes (use these,
    // not the gc's own, so the two agree); the clip is in logical coordinates
    void SetOrigin(const TPoint& aOrigin);
    void SetClip(const TRect& aRect);
    void NoClip();
    void Rect(TInt x1, TInt y1, TInt x2, TInt y2, TUint32 aCol);
    void RRect(TInt x1, TInt y1, TInt x2, TInt y2, TInt r, TUint32 aCol);
    void Frame(TInt x1, TInt y1, TInt x2, TInt y2, TUint32 aCol);
    void Circle(TInt cx, TInt cy, TInt r, TUint32 aCol);
    void Ring(TInt cx, TInt cy, TInt r, TUint32 aCol, TInt aW);
    void Poly(const TPoint* aPts, TInt aN, TUint32 aCol);
    void Lines(const TPoint* aPts, TInt aN, TUint32 aCol, TInt aW);
    void Text(TInt x, TInt y, const TDesC& aText, TUint32 aCol, TInt aSize, TBool aBold = EFalse);
    // text cut to maxw with ".." (pys60 fit)
    void TextFit(TInt x, TInt y, const TDesC& aText, TUint32 aCol, TInt aSize, TInt aMaxW, TBool aBold = EFalse);
    void TextCentre(TInt cx, TInt y, const TDesC& aText, TUint32 aCol, TInt aSize, TBool aBold = EFalse);
    TInt Width(const TDesC& aText, TInt aSize, TBool aBold = EFalse);
    void Fit(const TDesC& aText, TInt aSize, TInt aMaxW, TBool aBold, TDes& aOut);
    // word wrap; draws when aDraw; returns the lines used
    TInt Wrap(const TDesC& aText, TInt x, TInt y, TInt aMaxW, TInt aSize, TUint32 aCol,
              TInt aMaxLines, TBool aBold, TInt aStep, TBool aDraw);
    void Icon(TInt aIcon, TInt cx, TInt cy, TInt s, TUint32 aCol);
    void Image(const CFbsBitmap* aBmp, TInt x, TInt y) { iGc.BitBlt(TPoint(x, y), aBmp); }
    CFbsBitGc& Gc() { return iGc; }
private:
    void IconPoly(const TInt* aPm, TInt aN, TInt cx, TInt cy, TInt h, TUint32 aCol, TInt aDir);
    void IconLines(const TInt* aPm, TInt aN, TInt cx, TInt cy, TInt h, TUint32 aCol, TInt aW, TInt aDir);
    void IconRect(TInt x1, TInt y1, TInt x2, TInt y2, TInt cx, TInt cy, TInt h, TUint32 aCol);
    // smooth shapes in 1/256 pixel
    TBool Fill(gl::AaPath& aPath, TUint32 aCol);
    TBool PolyF(const TInt* aXy, TInt aN, TUint32 aCol);
    TBool LinesF(const TInt* aXy, TInt aN, TUint32 aCol, TInt aW256);
    CFbsBitGc& iGc;
    CUiFonts& iFonts;
    TInt iW;
    CFbsBitmap* iTarget;
    TPoint iOrigin;
    TRect iClip;            // device coordinates
    TBool iClipOn;
    };

// An offscreen bitmap with its device and gc.
class CUiCanvas : public CBase
    {
public:
    // aWs: a CWsBitmap (window server knows it: cheapest blit to a window)
    static CUiCanvas* NewL(const TSize& aSize, TDisplayMode aMode, TBool aWs = EFalse);
    ~CUiCanvas();
    CFbsBitmap* Bitmap() { return iBmp; }
    CFbsBitmapDevice* Device() { return iDev; }
    CFbsBitGc& Gc() { return *iGc; }
    TSize Size() const { return iBmp->SizeInPixels(); }
private:
    CFbsBitmap* iBmp;
    CFbsBitmapDevice* iDev;
    CFbsBitGc* iGc;
    };

// UTF-8 -> UTF-16 into a new HBufC (NULL-safe: empty text for NULL)
HBufC* UiFromUtf8L(const char* aUtf8);
HBufC* UiFromUtf8L(const TDesC8& aUtf8);
// "m:ss"
void UiFmtTime(TInt aSecs, TDes& aOut);
#endif
