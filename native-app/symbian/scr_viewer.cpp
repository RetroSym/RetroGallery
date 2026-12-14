// scr_viewer: one photo or video at a time.
//  - swipe sideways for the next / previous one (the neighbours are already decoded)
//  - pinch or double tap to zoom; drag to pan; flick to glide
//  - pull down to close, pull up for Details (and "Show all EXIF")
//  - tap to show / hide the bars; the strip of small pictures at the bottom scrubs
//  - favourite, share, edit, delete; more: slideshow, rename, hide, copy / paste edits
// Drawing: the fit view is a crisp box-filtered copy made once per photo; while a finger
// moves, the picture is scaled with the fast nearest-pixel blit; a moment after it
// stops, a crisp copy of just the visible part replaces it.
#include <e32math.h>
#include "screens.h"
#include "bmputil.h"
#include "ui_log.h"
#include "../core/gesture.h"
#include "../core/media.h"
#include "../core/exif.h"

using namespace gl;

const TInt KSwipeAnimUs = 260000;
const TInt KZoomAnimUs = 260000;
const TInt KCrispDelayUs = 140000;
const TInt KSlideUs = 3500000;
const i64 KOne = 65536;

class CViewerScreen : public CGalScreen
    {
public:
    CViewerScreen(CGalView& aView) : CGalScreen(aView), iBarPressed(-1) {}
    ~CViewerScreen();
    void ConstructL(const Vec<int>& aList, TInt aPos, TBool aSlideshow);
    void Draw(TUiPainter& aP);
    TBool Animate(TInt64 aNow);
    void Touch(TInt aFinger, TInt aType, const TPoint& aPt, TInt64 aT);
    void SheetChosen(TInt aSheet, TInt aOption);
    void GalleryChanged(TInt aWhat);
    void PhotoReady(TInt aItem, TInt aLevel);
    void PhotoFailed(TInt aItem, TInt aErr);
    TBool Busy() const;
    void Activated();
    void Deactivated();
    TBool Back();
private:
    // ---- per photo
    TInt Item(TInt aPos) const { return aPos >= 0 && aPos < iList.size() ? iList[aPos] : -1; }
    TInt Cur() const { return Item(iPos); }
    TBool IsVideo(TInt aItem) const;
    void GoTo(TInt aPos);
    void SetupZoom();
    void PictureSize(TInt aItem, TSize& aOut);
    // ---- drawing
    void DrawPhoto(TUiPainter& aP, TInt aItem, TInt aOffX, TBool aCurrent);
    void DrawFit(TUiPainter& aP, TInt aItem, TInt aOffX, TInt aOffY, TInt aScalePermille);
    void DrawZoomed(TUiPainter& aP);
    void DrawBars(TUiPainter& aP);
    void DrawStrip(TUiPainter& aP, TInt aY);
    void DrawInfo(TUiPainter& aP, TInt aY);
    CFbsBitmap* FitBitmap(TInt aItem, TRect& aDest);
    void MakeCrisp();
    void DropCrisp();
    // ---- actions
    void Action(TInt aWhich);
    void MoreSheet();
    void ToggleFav();
    void Share();
    void Edit();
    void PlayVideo();
    void LoadInfo();
    void RemapList();
    void RemoveCurrent();
    TInt StripPos(TInt aX) const;
    // geometry
    TInt TopH() const { return iView.U(52); }
    TInt BottomH() const { return iView.U(56); }
    TInt StripH() const { return iView.U(46); }

    Vec<int> iList;
    Vec<u64> iKeys;            // path keys, to find the photos again after a rescan
    TInt iPos;
    ZoomState iZ;
    TBool iZoomReady;
    // animations
    TAnim iZoomAnim;
    ZoomState iZFrom, iZTo;
    TAnim iSwipeAnim;
    TInt iSwipeX;              // current sideways offset of the strip of photos
    TInt iSwipeFrom, iSwipeTo, iSwipeDir;
    TInt iPullY;               // pull-down / pull-up distance
    TAnim iPullAnim;
    TInt iPullFrom;
    TAnim iBarsAnim;
    TBool iBars;
    TInt iInfoY;               // 0 = closed, >0 = height shown
    TRect iExifBtn;            // "Show all EXIF" in the details panel, as last drawn
    TAnim iInfoAnim;
    TInt iInfoFrom, iInfoTo;
    // fling while zoomed
    TInt iFlingVX, iFlingVY;
    TInt64 iFlingT;
    // touch
    TBool iDown[2];
    TPoint iF[2];
    TPoint iDownPt;
    TInt64 iDownT;
    TInt64 iLastTapT;
    TPoint iLastTapPt;
    TInt iMode;                // 0 none, 1 pan, 2 swipe, 3 pull, 4 pinch, 5 strip, 6 info scroll
    TBool iMoved;
    TInt iPinchDist;
    TPoint iPinchMid;
    VelocityTracker iVelX, iVelY;
    TInt iBarPressed;
    TInt64 iPendingTapT;       // single tap waits to see if a second one comes
    TPoint iPendingTapPt;
    // crisp rendering
    CFbsBitmap* iFit[3];       // fit copies, slot by item
    TInt iFitItem[3];
    TInt iFitLevel[3];
    CFbsBitmap* iCrisp;
    TRect iCrispFor;           // zoomRect it was made for (x, y, w, h packed)
    TInt64 iStillSince;
    // slideshow
    TBool iSlideshow;
    TInt64 iNextSlide;
    TAnim iSlideFade;
    // details
    TBool iInfoLoaded;
    JpegInfo iJi;
    TInt iInfoItem;
    TBool iFailed;
    };

CGalScreen* NewViewerL(CGalView& aView, const Vec<int>& aList, TInt aPos, TBool aSlideshow)
    {
    CViewerScreen* s = new (ELeave) CViewerScreen(aView);
    CleanupStack::PushL(s);
    s->ConstructL(aList, aPos, aSlideshow);
    CleanupStack::Pop(s);
    return s;
    }

void CViewerScreen::ConstructL(const Vec<int>& aList, TInt aPos, TBool aSlideshow)
    {
    iList.resize(aList.size());
    iKeys.resize(aList.size());
    Library& lib = iView.Gal().Lib();
    for (TInt i = 0; i < aList.size(); i++) { iList[i] = aList[i]; iKeys[i] = lib.pathKey(aList[i]); }
    for (TInt i = 0; i < 3; i++) { iFit[i] = NULL; iFitItem[i] = -1; iFitLevel[i] = 0; }
    iBars = !aSlideshow;
    iSlideshow = aSlideshow;
    iPos = -1;
    iInfoItem = -1;
    GoTo(aPos);
    if (iSlideshow) iNextSlide = iView.Now() + KSlideUs;
    }

CViewerScreen::~CViewerScreen()
    {
    for (TInt i = 0; i < 3; i++) delete iFit[i];
    delete iCrisp;
    }

void CViewerScreen::Activated()
    {
    iView.Thumbs().Pause(ETrue);           // full photos first
    if (iPos >= 0) iView.Photos().SetItems(Cur(), Item(iPos - 1), Item(iPos + 1));
    }

void CViewerScreen::Deactivated()
    {
    iView.Thumbs().Pause(EFalse);
    }

TBool CViewerScreen::Busy() const
    {
    return iDown[0] || iDown[1] || iZoomAnim.On() || iSwipeAnim.On() || iPullAnim.On() || iBarsAnim.On()
        || iInfoAnim.On() || iFlingVX || iFlingVY || iSlideshow || iPendingTapT
        || (iStillSince && !iCrisp && !zoomIsFit(iZ));
    }

TBool CViewerScreen::Back()
    {
    if (iInfoY > 0) { iInfoFrom = iInfoY; iInfoTo = 0; iInfoAnim.Start(iView.Now(), 220000); return ETrue; }
    if (iSlideshow) { iSlideshow = EFalse; iBars = ETrue; return ETrue; }
    if (!zoomIsFit(iZ)) { iZFrom = iZ; iZTo = iZ; iZTo.scale = iZTo.fit; zoomClamp(iZTo); iZoomAnim.Start(iView.Now(), KZoomAnimUs); return ETrue; }
    return EFalse;
    }

TBool CViewerScreen::IsVideo(TInt aItem) const
    {
    Library& lib = iView.Gal().Lib();
    return aItem >= 0 && aItem < lib.count() && lib.item(aItem).kind == kVideo;
    }

void CViewerScreen::PictureSize(TInt aItem, TSize& aOut)
    {
    aOut = TSize(0, 0);
    TSize full;
    if (iView.Photos().Picture(aItem, full)) aOut = full;
    if (aOut.iWidth <= 0)
        {
        Library& lib = iView.Gal().Lib();
        if (aItem >= 0 && aItem < lib.count() && lib.item(aItem).w)
            aOut = TSize(lib.item(aItem).w, lib.item(aItem).h);
        }
    if (aOut.iWidth <= 0) aOut = TSize(4, 3);
    }

void CViewerScreen::SetupZoom()
    {
    TSize s;
    PictureSize(Cur(), s);
    zoomInit(iZ, iView.W(), iView.H(), s.iWidth, s.iHeight);
    iZoomReady = iView.Photos().Picture(Cur(), s) != NULL;
    }

void CViewerScreen::GoTo(TInt aPos)
    {
    if (aPos < 0 || aPos >= iList.size()) return;
    iPos = aPos;
    iFailed = EFalse;
    DropCrisp();
    iView.Photos().SetItems(Cur(), Item(iPos - 1), Item(iPos + 1));
    SetupZoom();
    iInfoLoaded = EFalse;
    if (iInfoY > 0) LoadInfo();
    iView.Redraw();
    }

void CViewerScreen::DropCrisp()
    {
    delete iCrisp;
    iCrisp = NULL;
    iStillSince = 0;
    }

// ------------------------------------------------------------------ model events
void CViewerScreen::PhotoReady(TInt aItem, TInt aLevel)
    {
    if (aItem == Cur())
        {
        TSize s;
        PictureSize(aItem, s);
        if (!iZoomReady || s.iWidth != iZ.picW || s.iHeight != iZ.picH)
            {
            // the real size is known now: keep the same relative zoom
            TBool fit = zoomIsFit(iZ);
            i64 rel = iZ.fit ? iZ.scale * KOne / iZ.fit : KOne;
            i64 px = iZ.picW ? iZ.panX * s.iWidth / iZ.picW : 0;
            i64 py = iZ.picH ? iZ.panY * s.iHeight / iZ.picH : 0;
            zoomInit(iZ, iView.W(), iView.H(), s.iWidth, s.iHeight);
            if (!fit) { iZ.scale = iZ.fit * rel / KOne; iZ.panX = px; iZ.panY = py; zoomClamp(iZ); }
            iZoomReady = ETrue;
            }
        DropCrisp();
        if (!zoomIsFit(iZ)) iStillSince = iView.Now();
        (void)aLevel;
        }
    iView.Redraw();
    }

void CViewerScreen::PhotoFailed(TInt aItem, TInt aErr)
    {
    if (aItem == Cur())
        {
        iFailed = ETrue;
        UiLog(_L("viewer: photo failed %d"), aErr);
        }
    }

void CViewerScreen::RemapList()
    {
    // the library was rebuilt: find each photo again by its path key
    Library& lib = iView.Gal().Lib();
    TInt n = lib.count();
    // small open hash of path keys -> item
    TInt cap = 16;
    while (cap < n * 2) cap <<= 1;
    Vec<int> table;
    table.resize(cap);
    for (TInt i = 0; i < cap; i++) table[i] = -1;
    for (TInt i = 0; i < n; i++)
        {
        u64 k = lib.pathKey(i);
        TInt h = (TInt)(k & (cap - 1));
        while (table[h] >= 0) h = (h + 1) & (cap - 1);
        table[h] = i;
        }
    TInt w = 0;
    TInt newPos = 0;
    for (TInt i = 0; i < iList.size(); i++)
        {
        u64 k = iKeys[i];
        TInt h = (TInt)(k & (cap - 1));
        TInt found = -1;
        while (table[h] >= 0) { if (lib.pathKey(table[h]) == k) { found = table[h]; break; } h = (h + 1) & (cap - 1); }
        if (found < 0) continue;
        if (i == iPos) newPos = w;
        else if (i < iPos) newPos = w + 1;
        iList[w] = found;
        iKeys[w] = k;
        w++;
        }
    iList.resize(w);
    iKeys.resize(w);
    if (!w) { iView.Pop(ETransFade); return; }
    if (newPos >= w) newPos = w - 1;
    iPos = -1;
    for (TInt i = 0; i < 3; i++) { delete iFit[i]; iFit[i] = NULL; iFitItem[i] = -1; }
    GoTo(newPos);
    }

void CViewerScreen::GalleryChanged(TInt aWhat)
    {
    if (aWhat & EGalLibrary) RemapList();
    }

void CViewerScreen::RemoveCurrent()
    {
    for (TInt i = iPos; i + 1 < iList.size(); i++) { iList[i] = iList[i + 1]; iKeys[i] = iKeys[i + 1]; }
    iList.resize(iList.size() - 1);
    iKeys.resize(iKeys.size() - 1);
    if (!iList.size()) { iView.Pop(ETransFade); return; }
    TInt p = iPos >= iList.size() ? iList.size() - 1 : iPos;
    iPos = -1;
    GoTo(p);
    }

// ------------------------------------------------------------------ drawing
CFbsBitmap* CViewerScreen::FitBitmap(TInt aItem, TRect& aDest)
    {
    TSize full;
    TInt level = 0;
    CFbsBitmap* src = iView.Photos().Picture(aItem, full, &level);
    CGalView& v = iView;
    if (!src) return NULL;
    if (full.iWidth <= 0) full = src->SizeInPixels();
    // fit rect
    TInt vw = v.W(), vh = v.H();
    TInt w = vw, h = (TInt)((TInt64)full.iHeight * vw / full.iWidth);
    if (h > vh) { h = vh; w = (TInt)((TInt64)full.iWidth * vh / full.iHeight); }
    if (w < 1) w = 1;
    if (h < 1) h = 1;
    aDest = TRect(TPoint((vw - w) / 2, (vh - h) / 2), TSize(w, h));
    // cached copy?
    TInt slot = -1;
    for (TInt i = 0; i < 3; i++) if (iFitItem[i] == aItem) slot = i;
    // a screen copy made from level 2 is as sharp as one from the deep-zoom detail
    // (and that one is huge and slow to shrink), so keep it after zooming back out
    if (slot >= 0 && iFit[slot] && iFit[slot]->SizeInPixels() == TSize(w, h)
        && (iFitLevel[slot] == level || (iFitLevel[slot] >= 2 && level >= 2)))
        return iFit[slot];
    // pictures smaller than the screen are drawn as they are
    TSize ss = src->SizeInPixels();
    if (ss.iWidth <= w && ss.iHeight <= h) return src;
    if (slot < 0)
        {
        // reuse the slot of a photo that is not around any more
        for (TInt i = 0; i < 3 && slot < 0; i++)
            if (iFitItem[i] != Cur() && iFitItem[i] != Item(iPos - 1) && iFitItem[i] != Item(iPos + 1)) slot = i;
        if (slot < 0) slot = 0;
        }
    delete iFit[slot];
    iFit[slot] = NULL;
    iFitItem[slot] = -1;
    CFbsBitmap* b = NULL;
    TRAPD(err, b = ScaledCopyL(*src, TRect(ss), TSize(w, h)));
    if (err != KErrNone) return src;     // drawn with the fast scaler instead
    iFit[slot] = b;
    iFitItem[slot] = aItem;
    iFitLevel[slot] = level;
    return b;
    }

void CViewerScreen::DrawFit(TUiPainter& aP, TInt aItem, TInt aOffX, TInt aOffY, TInt aScalePermille)
    {
    CGalView& v = iView;
    TRect dest;
    CFbsBitmap* b = FitBitmap(aItem, dest);
    if (!b)
        {
        // nothing decoded yet: the grid thumbnail, stretched, keeps the swipe from looking empty
        TSize s;
        PictureSize(aItem, s);
        TInt w = v.W(), h = (TInt)((TInt64)s.iHeight * v.W() / s.iWidth);
        if (h > v.H()) { h = v.H(); w = (TInt)((TInt64)s.iWidth * v.H() / s.iHeight); }
        dest = TRect(TPoint((v.W() - w) / 2, (v.H() - h) / 2), TSize(w, h));
        CFbsBitmap* t = v.Thumbs().Get(aItem, ETrue);
        if (aScalePermille != 1000)
            {
            TPoint c = dest.Center();
            TInt hw = dest.Width() * aScalePermille / 2000, hh = dest.Height() * aScalePermille / 2000;
            dest = TRect(c.iX - hw, c.iY - hh, c.iX + hw, c.iY + hh);
            }
        dest.Move(aOffX, aOffY);
        if (t)
            {
            // the thumbnail is a centre crop; draw its middle at the picture's shape
            TSize ts = t->SizeInPixels();
            TInt sw = ts.iWidth, sh = ts.iHeight;
            if (dest.Width() * sh > dest.Height() * sw) sh = sw * dest.Height() / Max(1, dest.Width());
            else sw = sh * dest.Width() / Max(1, dest.Height());
            aP.Gc().DrawBitmap(dest, t, TRect(TPoint((ts.iWidth - sw) / 2, (ts.iHeight - sh) / 2), TSize(sw, sh)));
            }
        else aP.Rect(dest.iTl.iX, dest.iTl.iY, dest.iBr.iX, dest.iBr.iY, KUiCell);
        return;
        }
    if (aScalePermille != 1000)
        {
        TPoint c = dest.Center();
        TInt hw = dest.Width() * aScalePermille / 2000, hh = dest.Height() * aScalePermille / 2000;
        dest = TRect(c.iX - hw, c.iY - hh, c.iX + hw, c.iY + hh);
        dest.Move(aOffX, aOffY);
        aP.Gc().DrawBitmap(dest, b);
        return;
        }
    dest.Move(aOffX, aOffY);
    TSize bs = b->SizeInPixels();
    if (bs == dest.Size()) aP.Gc().BitBlt(dest.iTl, b);
    else aP.Gc().DrawBitmap(dest, b);
    }

void CViewerScreen::DrawZoomed(TUiPainter& aP)
    {
    CGalView& v = iView;
    TSize full;
    CFbsBitmap* src = v.Photos().Picture(Cur(), full);
    TInt x, y, w, h;
    zoomRect(iZ, x, y, w, h);
    if (iCrisp && iCrispFor == TRect(TPoint(x, y), TSize(w, h)))
        {
        // crisp copy of the visible part
        TRect vis(TPoint(x, y), TSize(w, h));
        vis.Intersection(TRect(TPoint(0, 0), TSize(v.W(), v.H())));
        aP.Gc().BitBlt(vis.iTl, iCrisp);
        return;
        }
    if (!src) { DrawFit(aP, Cur(), 0, 0, 1000); return; }
    if (full.iWidth <= 0) full = src->SizeInPixels();
    TSize ss = src->SizeInPixels();
    // the visible part of the picture, mapped into the source bitmap
    TRect dest(TPoint(x, y), TSize(w, h));
    TRect vis = dest;
    vis.Intersection(TRect(TPoint(0, 0), TSize(v.W(), v.H())));
    if (vis.IsEmpty()) return;
    TInt sx1 = (TInt)((TInt64)(vis.iTl.iX - x) * ss.iWidth / w);
    TInt sy1 = (TInt)((TInt64)(vis.iTl.iY - y) * ss.iHeight / h);
    TInt sx2 = (TInt)((TInt64)(vis.iBr.iX - x) * ss.iWidth / w + 1);
    TInt sy2 = (TInt)((TInt64)(vis.iBr.iY - y) * ss.iHeight / h + 1);
    TRect srect(Max(0, sx1), Max(0, sy1), Min(ss.iWidth, sx2), Min(ss.iHeight, sy2));
    aP.Gc().DrawBitmap(vis, src, srect);
    }

void CViewerScreen::MakeCrisp()
    {
    CGalView& v = iView;
    TSize full;
    CFbsBitmap* src = v.Photos().Picture(Cur(), full);
    if (!src) return;
    TInt x, y, w, h;
    zoomRect(iZ, x, y, w, h);
    TSize ss = src->SizeInPixels();
    TRect vis(TPoint(x, y), TSize(w, h));
    vis.Intersection(TRect(TPoint(0, 0), TSize(v.W(), v.H())));
    if (vis.IsEmpty()) return;
    // only worth it when the source has more pixels than the screen shows (box filter helps)
    if ((TInt64)ss.iWidth * 10 < (TInt64)w * 11) { iStillSince = 0; return; }
    TInt sx1 = (TInt)((TInt64)(vis.iTl.iX - x) * ss.iWidth / w);
    TInt sy1 = (TInt)((TInt64)(vis.iTl.iY - y) * ss.iHeight / h);
    TInt sx2 = (TInt)((TInt64)(vis.iBr.iX - x) * ss.iWidth / w);
    TInt sy2 = (TInt)((TInt64)(vis.iBr.iY - y) * ss.iHeight / h);
    TRect srect(Max(0, sx1), Max(0, sy1), Min(ss.iWidth, Max(sx1 + 1, sx2)), Min(ss.iHeight, Max(sy1 + 1, sy2)));
    CFbsBitmap* b = NULL;
    TRAPD(err, b = ScaledCopyL(*src, srect, vis.Size()));
    iStillSince = 0;
    if (err != KErrNone) return;
    delete iCrisp;
    iCrisp = b;
    iCrispFor = TRect(TPoint(x, y), TSize(w, h));
    }

void CViewerScreen::DrawPhoto(TUiPainter& aP, TInt aItem, TInt aOffX, TBool aCurrent)
    {
    CGalView& v = iView;
    if (aItem < 0) return;
    if (aCurrent && !zoomIsFit(iZ) && !iPullY) { DrawZoomed(aP); return; }
    TInt scale = 1000;
    TInt offY = 0;
    if (aCurrent && iPullY > 0)
        {
        // pulled down: the photo follows the finger and shrinks a little
        offY = iPullY;
        scale = 1000 - Min(300, iPullY * 600 / v.H());
        }
    DrawFit(aP, aItem, aOffX, offY, scale);
    if (IsVideo(aItem))
        {
        TInt cx = v.W() / 2 + aOffX, cy = v.H() / 2 + offY;
        aP.Circle(cx, cy, v.U(34), 0x000000);
        aP.Ring(cx, cy, v.U(34), KUiFg, 3);
        aP.Icon(EIcPlay, cx + v.U(3), cy, v.U(26), KUiFg);
        }
    if (aCurrent && iFailed)
        aP.TextCentre(v.W() / 2 + aOffX, v.H() / 2 + v.U(60), _L("This picture can't be opened"), KUiSub, v.U(14));
    }

void CViewerScreen::Draw(TUiPainter& aP)
    {
    CGalView& v = iView;
    TInt64 now = v.Now();
    // background: black, see-through towards the grid while pulled down
    aP.Rect(0, 0, v.W(), v.H(), KUiBg);
    TInt gap = v.U(20);
    TInt cur = Cur();
    if (iSwipeX > 0) DrawPhoto(aP, Item(iPos - 1), iSwipeX - v.W() - gap, EFalse);
    if (iSwipeX < 0) DrawPhoto(aP, Item(iPos + 1), iSwipeX + v.W() + gap, EFalse);
    if (iInfoY > 0)
        {
        // details open: the photo moves up to make room
        TInt shift = Min(iInfoY, v.H() / 3);
        DrawFit(aP, cur, 0, -shift, 1000);
        }
    else DrawPhoto(aP, cur, iSwipeX, ETrue);
    if (iPullY > 0) v.Dim(aP.Gc(), TRect(0, 0, v.W(), v.H()), Min(160, iPullY * 255 / v.H()));
    if (iSlideshow && iSlideFade.On())
        {
        TInt t = iSlideFade.Value(now);
        v.Dim(aP.Gc(), TRect(0, 0, v.W(), v.H()), 255 * (1000 - t) / 1000);
        }
    if (iInfoY > 0) DrawInfo(aP, v.H() - iInfoY);
    DrawBars(aP);
    (void)now;
    }

void CViewerScreen::DrawBars(TUiPainter& aP)
    {
    CGalView& v = iView;
    TInt t = iBarsAnim.On() ? iBarsAnim.Value(v.Now()) : 1000;
    TInt shown = iBars ? t : 1000 - t;          // 0..1000
    if (shown <= 0 || iPullY > 0) return;
    TInt topY = -TopH() + TopH() * shown / 1000;
    TInt botH = BottomH() + (iInfoY > 0 ? 0 : StripH());
    TInt botY = v.H() - botH * shown / 1000;
    // top: back, date, more
    Library& lib = v.Gal().Lib();
    TInt cur = Cur();
    aP.Rect(0, topY, v.W(), topY + TopH(), KUiBar);
    aP.Icon(EIcBack, v.U(24), topY + TopH() / 2, v.U(22), KUiAcc);
    aP.Icon(EIcMore, v.W() - v.U(26), topY + TopH() / 2, v.U(22), KUiAcc);
    if (cur >= 0)
        {
        const MediaItem& m = lib.item(cur);
        TTime tm(m.time);
        TBuf<40> d, tt;
        TRAP_IGNORE(tm.FormatL(d, _L("%F%D %N %Y")));
        TRAP_IGNORE(tm.FormatL(tt, _L("%F%H:%T")));
        aP.TextCentre(v.W() / 2, topY + v.U(8), d, KUiFg, v.U(15), ETrue);
        aP.TextCentre(v.W() / 2, topY + v.U(28), tt, KUiSub, v.U(12));
        }
    // bottom: strip + buttons
    aP.Rect(0, botY, v.W(), v.H(), KUiBar);
    TInt by = botY;
    if (iInfoY <= 0) { DrawStrip(aP, by); by += StripH(); }
    TInt icons[5] = { EIcShare, EIcHeart, EIcEdit, EIcInfo, EIcTrash };
    if (cur >= 0 && v.Gal().HasFlag(cur, kFlagFav)) icons[1] = EIcHeartOn;
    if (IsVideo(cur)) icons[2] = EIcPlay;
    TInt bw = v.W() / 5;
    for (TInt i = 0; i < 5; i++)
        {
        if (iBarPressed == 10 + i) aP.Rect(bw * i, by, bw * (i + 1), by + BottomH(), 0x1C1C1E);
        TUint32 col = i == 1 && icons[1] == EIcHeartOn ? KUiFg : KUiAcc;
        if (i == 4) col = KUiAcc;
        aP.Icon(icons[i], bw * i + bw / 2, by + BottomH() / 2, v.U(22), col);
        }
    }

void CViewerScreen::DrawStrip(TUiPainter& aP, TInt aY)
    {
    CGalView& v = iView;
    TInt h = StripH() - v.U(8);
    TInt cw = v.U(30);                  // other photos are narrow
    TInt big = v.U(44);                 // the current one is wider
    TInt cx = v.W() / 2;
    TInt y = aY + v.U(4);
    // current
    v.DrawThumb(aP, Cur(), cx - big / 2, y, big, h, EFalse, ETrue);
    // left and right
    for (TInt k = 1; k < 12; k++)
        {
        TInt xl = cx - big / 2 - v.U(2) - k * (cw + v.U(2));
        TInt xr = cx + big / 2 + v.U(2) + (k - 1) * (cw + v.U(2));
        if (xl + cw > 0 && Item(iPos - k) >= 0) v.DrawThumb(aP, Item(iPos - k), xl, y, cw, h, EFalse, ETrue);
        if (xr < v.W() && Item(iPos + k) >= 0) v.DrawThumb(aP, Item(iPos + k), xr, y, cw, h, EFalse, ETrue);
        }
    }

TInt CViewerScreen::StripPos(TInt aX) const
    {
    CGalView& v = iView;
    TInt cx = v.W() / 2, big = v.U(44), cw = v.U(30) + v.U(2);
    if (aX >= cx - big / 2 && aX < cx + big / 2) return iPos;
    if (aX < cx) return Max(0, iPos - 1 - (cx - big / 2 - aX) / cw);
    return Min(iList.size() - 1, iPos + 1 + (aX - cx - big / 2) / cw);
    }

// ------------------------------------------------------------------ details
void CViewerScreen::LoadInfo()
    {
    clearJpegInfo(iJi);
    iInfoLoaded = ETrue;
    iInfoItem = Cur();
    if (IsVideo(Cur())) return;
    TFileName path;
    iView.Gal().PathOf(Cur(), path);
    RFile f;
    if (f.Open(iView.Gal().Fs(), path, EFileRead | EFileShareReadersOnly) != KErrNone) return;
    HBufC8* b = HBufC8::New(128 * 1024);
    if (b)
        {
        TPtr8 p = b->Des();
        f.Read(p, 128 * 1024);
        u32 need = 0;
        parseJpeg(p.Ptr(), p.Length(), iJi, &need);
        delete b;
        }
    f.Close();
    }

static void Line(TUiPainter& aP, CGalView& v, TInt& y, const TDesC& aLabel, const TDesC& aValue)
    {
    if (!aValue.Length()) return;
    aP.Text(v.U(16), y, aLabel, KUiSub, v.U(13));
    aP.TextFit(v.U(120), y, aValue, KUiFg, v.U(14), v.W() - v.U(136));
    y += v.U(24);
    }

void CViewerScreen::DrawInfo(TUiPainter& aP, TInt aY)
    {
    CGalView& v = iView;
    if (!iInfoLoaded || iInfoItem != Cur()) LoadInfo();
    aP.RRect(0, aY, v.W(), v.H() + v.U(20), v.U(16), KUiCard);
    aP.RRect(v.W() / 2 - v.U(18), aY + v.U(6), v.W() / 2 + v.U(18), aY + v.U(10), v.U(2), KUiDim);
    Library& lib = v.Gal().Lib();
    TInt cur = Cur();
    if (cur < 0) return;
    const MediaItem& m = lib.item(cur);
    TInt y = aY + v.U(20);
    TTime tm(m.time);
    TBuf<64> d;
    TRAP_IGNORE(tm.FormatL(d, _L("%E, %F%D %N %Y  %F%H:%T")));
    aP.TextFit(v.U(16), y, d, KUiFg, v.U(17), v.W() - v.U(32), ETrue);
    y += v.U(30);
    iExifBtn = TRect();
    if (m.kind != kVideo)
        {
        // the full EXIF list: at the top, so the bottom bar never covers it
        TInt bh = v.U(40);
        iExifBtn = TRect(v.U(16), y, v.W() - v.U(16), y + bh);
        aP.RRect(iExifBtn.iTl.iX, y, iExifBtn.iBr.iX, y + bh, v.U(10), iBarPressed == 20 ? 0x48484A : 0x2C2C2E);
        aP.Icon(EIcInfo, v.U(36), y + bh / 2, v.U(18), KUiAcc);
        aP.Text(v.U(56), y + (bh - v.U(16)) / 2, _L("Show all EXIF"), KUiAcc, v.U(16));
        aP.Icon(EIcNext, v.W() - v.U(34), y + bh / 2, v.U(12), KUiDim);
        y += bh + v.U(12);
        }
    TBuf<128> name;
    name.Copy(TPtrC((const TText*)lib.name(cur), wlen(lib.name(cur))).Left(128));
    Line(aP, v, y, _L("Name"), name);
    const wch* folder = lib.folderPath(m.folder);
    TBuf<128> fp;
    fp.Copy(TPtrC((const TText*)folder, wlen(folder)).Left(128));
    Line(aP, v, y, _L("Folder"), fp);
    TBuf<64> s;
    char buf[48];
    formatSize(m.size, buf, sizeof(buf));
    s.Copy(TPtrC8((const TUint8*)buf));
    if (m.w && m.h)
        {
        s.Append(_L(", "));
        s.AppendNum(m.w);
        s.Append(_L(" x "));
        s.AppendNum(m.h);
        TInt mp10 = (TInt)((TInt64)m.w * m.h / 100000);
        s.Append(_L(", "));
        s.AppendNum(mp10 / 10);
        s.Append('.');
        s.AppendNum(mp10 % 10);
        s.Append(_L(" MP"));
        }
    Line(aP, v, y, _L("Size"), s);
    if (m.kind == kVideo && m.durMs)
        {
        formatDuration(m.durMs, buf, sizeof(buf));
        s.Copy(TPtrC8((const TUint8*)buf));
        Line(aP, v, y, _L("Length"), s);
        }
    if (iJi.model[0] || iJi.make[0])
        {
        s.Copy(TPtrC8((const TUint8*)iJi.make).Left(30));
        if (s.Length() && iJi.model[0]) s.Append(' ');
        TBuf<40> mo;
        mo.Copy(TPtrC8((const TUint8*)iJi.model).Left(40));
        if (s.Length() + mo.Length() <= s.MaxLength()) s.Append(mo);
        Line(aP, v, y, _L("Camera"), s);
        }
    s.Zero();
    if (iJi.expDen && iJi.expNum)
        {
        if (iJi.expNum < iJi.expDen) { s.Append(_L("1/")); s.AppendNum((TInt)((iJi.expDen + iJi.expNum / 2) / iJi.expNum)); }
        else { s.AppendNum((TInt)(iJi.expNum / iJi.expDen)); }
        s.Append(_L(" s"));
        }
    if (iJi.fDen && iJi.fNum)
        {
        if (s.Length()) s.Append(_L("   "));
        TInt f10 = (TInt)(iJi.fNum * 10 / iJi.fDen);
        s.Append(_L("f/"));
        s.AppendNum(f10 / 10);
        s.Append('.');
        s.AppendNum(f10 % 10);
        }
    if (iJi.iso)
        {
        if (s.Length()) s.Append(_L("   "));
        s.Append(_L("ISO "));
        s.AppendNum(iJi.iso);
        }
    Line(aP, v, y, _L("Exposure"), s);
    s.Zero();
    if (iJi.focDen && iJi.focNum)
        {
        TInt f100 = (TInt)((TInt64)iJi.focNum * 100 / iJi.focDen);
        s.AppendNum(f100 / 100);
        s.Append('.');
        s.AppendNumFixedWidth(f100 % 100, EDecimal, 2);
        s.Append(_L(" mm"));
        }
    if (iJi.flash >= 0)
        {
        if (s.Length()) s.Append(_L(", "));
        s.Append(iJi.flash & 1 ? _L("flash fired") : _L("no flash"));
        }
    Line(aP, v, y, _L("Lens"), s);
    if (iJi.hasGps)
        {
        s.Zero();
        TRealFormat rf(10, 5);
        s.AppendNum((TReal)iJi.latE6 / 1000000.0, rf);
        s.Append(_L(", "));
        s.AppendNum((TReal)iJi.lonE6 / 1000000.0, rf);
        Line(aP, v, y, _L("Location"), s);
        }
    }

// ------------------------------------------------------------------ animation
TBool CViewerScreen::Animate(TInt64 aNow)
    {
    TBool more = EFalse;
    CGalView& v = iView;
    if (iZoomAnim.On())
        {
        TInt t = iZoomAnim.Value(aNow);
        iZ.scale = iZFrom.scale + (iZTo.scale - iZFrom.scale) * t / 1000;
        iZ.panX = iZFrom.panX + (iZTo.panX - iZFrom.panX) * t / 1000;
        iZ.panY = iZFrom.panY + (iZTo.panY - iZFrom.panY) * t / 1000;
        if (!iZoomAnim.On()) { iZ = iZTo; iStillSince = aNow; }
        delete iCrisp;
        iCrisp = NULL;
        more = ETrue;
        }
    if (iSwipeAnim.On())
        {
        TInt t = iSwipeAnim.Value(aNow);
        iSwipeX = Lerp(iSwipeFrom, iSwipeTo, t);
        if (!iSwipeAnim.On())
            {
            iSwipeX = 0;
            if (iSwipeDir) GoTo(iPos + iSwipeDir);
            iSwipeDir = 0;
            }
        more = ETrue;
        }
    if (iPullAnim.On())
        {
        TInt t = iPullAnim.Value(aNow);
        iPullY = Lerp(iPullFrom, 0, t);
        more = ETrue;
        }
    if (iInfoAnim.On())
        {
        TInt t = iInfoAnim.Value(aNow);
        iInfoY = Lerp(iInfoFrom, iInfoTo, t);
        more = ETrue;
        }
    if (iBarsAnim.On()) more = ETrue;
    if (iFlingVX || iFlingVY)
        {
        TInt64 dt = aNow - iFlingT;
        iFlingT = aNow;
        if (dt > 50000) dt = 50000;
        TInt dx = (TInt)(iFlingVX * dt / 1000000), dy = (TInt)(iFlingVY * dt / 1000000);
        zoomPan(iZ, dx, dy);
        // friction
        iFlingVX = iFlingVX * 90 / 100;
        iFlingVY = iFlingVY * 90 / 100;
        if (Abs(iFlingVX) < 40 && Abs(iFlingVY) < 40) { iFlingVX = iFlingVY = 0; iStillSince = aNow; }
        delete iCrisp;
        iCrisp = NULL;
        more = ETrue;
        }
    // a single tap waits 260 ms in case a second tap makes it a double tap
    if (iPendingTapT && aNow - iPendingTapT > 260000)
        {
        iPendingTapT = 0;
        if (iSlideshow) { iSlideshow = EFalse; iBars = ETrue; iBarsAnim.Start(aNow, 200000); }
        else if (IsVideo(Cur()) && Abs(iPendingTapPt.iX - v.W() / 2) < v.U(50) && Abs(iPendingTapPt.iY - v.H() / 2) < v.U(50))
            PlayVideo();
        else { iBars = !iBars; iBarsAnim.Start(aNow, 200000); }
        more = ETrue;
        }
    else if (iPendingTapT) more = ETrue;
    // crisp redraw once zoomed and still
    if (iStillSince && !iDown[0] && !iDown[1] && !more && aNow - iStillSince > KCrispDelayUs)
        {
        if (!zoomIsFit(iZ)) MakeCrisp();
        iStillSince = 0;
        more = ETrue;
        // deeper detail for deep zoom
        if (zoomReduction(iZ) == 0 || iZ.scale > iZ.fit * 3) v.Photos().WantDetail(Cur());
        }
    else if (iStillSince) more = ETrue;
    // slideshow
    if (iSlideshow)
        {
        if (aNow >= iNextSlide)
            {
            iNextSlide = aNow + KSlideUs;
            TInt next = iPos + 1 < iList.size() ? iPos + 1 : 0;
            GoTo(next);
            iSlideFade.Start(aNow, 600000);
            }
        more = ETrue;
        }
    return more;
    }

// ------------------------------------------------------------------ touch
static TInt Dist(const TPoint& a, const TPoint& b)
    {
    TInt dx = a.iX - b.iX, dy = a.iY - b.iY;
    TReal r = 0;
    Math::Sqrt(r, (TReal)(dx * dx + dy * dy));
    return (TInt)r;
    }

void CViewerScreen::Touch(TInt aFinger, TInt aType, const TPoint& aPt, TInt64 aT)
    {
    CGalView& v = iView;
    if (aFinger == 1)
        {
        if (aType == ETouchDown && iDown[0] && !IsVideo(Cur()) && iInfoY <= 0)
            {
            // two fingers: pinch (whatever the first finger was doing turns into it)
            iDown[1] = ETrue;
            iF[1] = aPt;
            if (iMode == 2) { iSwipeX = 0; }
            iMode = 4;
            iPinchDist = Max(1, Dist(iF[0], iF[1]));
            iPinchMid = TPoint((iF[0].iX + iF[1].iX) / 2, (iF[0].iY + iF[1].iY) / 2);
            iFlingVX = iFlingVY = 0;
            iPendingTapT = 0;
            }
        else if (aType == ETouchMove && iDown[1])
            {
            iF[1] = aPt;
            if (iMode == 4)
                {
                TInt d = Max(1, Dist(iF[0], iF[1]));
                TPoint mid((iF[0].iX + iF[1].iX) / 2, (iF[0].iY + iF[1].iY) / 2);
                zoomPan(iZ, mid.iX - iPinchMid.iX, mid.iY - iPinchMid.iY);
                zoomBy(iZ, (i64)d * KOne / iPinchDist, mid.iX, mid.iY);
                iPinchDist = d;
                iPinchMid = mid;
                delete iCrisp;
                iCrisp = NULL;
                }
            }
        else if (aType == ETouchUp)
            {
            iDown[1] = EFalse;
            if (iMode == 4)
                {
                // carry on panning with the finger left
                iMode = iDown[0] ? 1 : 0;
                iDownPt = iF[0];
                iStillSince = aT;
                velReset(iVelX);
                velReset(iVelY);
                }
            }
        return;
        }
    switch (aType)
        {
    case ETouchDown:
        {
        iDown[0] = ETrue;
        iF[0] = iDownPt = aPt;
        iDownT = aT;
        iMoved = EFalse;
        iMode = 0;
        iBarPressed = -1;
        iFlingVX = iFlingVY = 0;
        velReset(iVelX);
        velReset(iVelY);
        velAdd(iVelX, aPt.iX, aT);
        velAdd(iVelY, aPt.iY, aT);
        if (iSwipeAnim.On() || iZoomAnim.On() || iPullAnim.On()) { iMode = 7; break; }   // let it finish
        if (iInfoY > 0 && !iExifBtn.IsEmpty() && iExifBtn.Contains(aPt) && !IsVideo(Cur()))
            { iBarPressed = 20; v.Redraw(); break; }
        TInt barsH = iBars && !iSlideshow ? 1 : 0;
        if (barsH)
            {
            if (aPt.iY < TopH()) { iBarPressed = aPt.iX < v.U(60) ? 0 : aPt.iX > v.W() - v.U(60) ? 1 : -1; break; }
            if (aPt.iY >= v.H() - BottomH()) { iBarPressed = 10 + aPt.iX * 5 / v.W(); break; }
            if (iInfoY <= 0 && aPt.iY >= v.H() - BottomH() - StripH()) { iMode = 5; break; }
            }
        if (iInfoY > 0 && aPt.iY >= v.H() - iInfoY)
            {
            iMode = 6;
            break;
            }
        }
        break;
    case ETouchMove:
        {
        if (!iDown[0]) break;
        TPoint last = iF[0];
        iF[0] = aPt;
        velAdd(iVelX, aPt.iX, aT);
        velAdd(iVelY, aPt.iY, aT);
        if (iMode == 7 || iMode == 4 || iBarPressed >= 0) break;
        TInt dx = aPt.iX - iDownPt.iX, dy = aPt.iY - iDownPt.iY;
        if (!iMoved && (Abs(dx) > v.U(8) || Abs(dy) > v.U(8))) iMoved = ETrue;
        if (!iMoved) break;
        if (iMode == 5)
            {
            // scrub the strip
            TInt p = StripPos(aPt.iX);
            if (p != iPos && Abs(aPt.iX - v.W() / 2) > v.U(22)) GoTo(p);
            break;
            }
        if (iMode == 6)
            {
            // drag the details panel down to close it
            if (dy > 0) iInfoY = Max(0, Min(v.H() / 2, v.H() / 2 - dy));
            break;
            }
        if (iMode == 0)
            {
            TBool fit = zoomIsFit(iZ);
            if (!fit) iMode = 1;
            else if (Abs(dx) >= Abs(dy)) iMode = 2;
            else iMode = 3;
            }
        if (iMode == 1)
            {
            // pan; at the edge of the picture, a sideways drag becomes a swipe
            TInt ddx = aPt.iX - last.iX, ddy = aPt.iY - last.iY;
            TInt edge = zoomEdge(iZ, ddx);
            if (edge != 0 && Abs(ddx) > Abs(ddy) && iSwipeX == 0 && Abs(dx) > v.U(40))
                {
                iMode = 2;
                iDownPt = TPoint(aPt.iX - ddx, aPt.iY);
                }
            else
                {
                zoomPan(iZ, ddx, ddy);
                delete iCrisp;
                iCrisp = NULL;
                }
            }
        if (iMode == 2)
            {
            TInt sx = aPt.iX - iDownPt.iX;
            // resist at the ends of the list
            if ((sx > 0 && iPos == 0) || (sx < 0 && iPos == iList.size() - 1)) sx /= 3;
            iSwipeX = sx;
            }
        if (iMode == 3)
            {
            if (dy > 0) iPullY = dy;          // pull down to close
            else if (iInfoY <= 0 || iInfoY < v.H() / 2) iInfoY = Min(v.H() / 2, -dy);   // up: details
            }
        }
        break;
    case ETouchUp:
        {
        iDown[0] = EFalse;
        if (iMode == 7) { iMode = 0; break; }
        if (iMode == 4) { iMode = 0; break; }
        if (iBarPressed >= 0)
            {
            TInt b = iBarPressed;
            iBarPressed = -1;
            if (b == 20)
                {
                v.Redraw();
                if (iExifBtn.Contains(aPt) && iInfoY > 0 && !IsVideo(Cur()))
                    {
                    CGalScreen* s = NULL;
                    TRAPD(err, s = NewExifScreenL(v, Cur()));
                    if (err == KErrNone && s) v.Push(s);
                    else v.Toast(_L("Could not read this photo's EXIF"));
                    }
                break;
                }
            if (b == 0 && aPt.iY < TopH() && aPt.iX < v.U(60)) { v.Pop(ETransFade); return; }
            if (b == 1 && aPt.iY < TopH() && aPt.iX > v.W() - v.U(60)) { MoreSheet(); break; }
            if (b >= 10 && aPt.iY >= v.H() - BottomH() && 10 + aPt.iX * 5 / v.W() == b) Action(b - 10);
            break;
            }
        TInt vx = velGet(iVelX, aT), vy = velGet(iVelY, aT);
        if (!iMoved)
            {
            if (iMode == 5) { TInt p = StripPos(aPt.iX); if (p != iPos) GoTo(p); break; }
            if (iMode == 6) break;          // a tap on the panel itself
            // tap or double tap
            if (iLastTapT && aT - iLastTapT < 300000 && Abs(aPt.iX - iLastTapPt.iX) < v.U(40)
                && Abs(aPt.iY - iLastTapPt.iY) < v.U(40) && !IsVideo(Cur()) && iInfoY <= 0)
                {
                iPendingTapT = 0;
                iLastTapT = 0;
                iZFrom = iZ;
                iZTo = iZ;
                zoomDoubleTap(iZTo, aPt.iX, aPt.iY);
                iZoomAnim.Start(aT, KZoomAnimUs);
                if (!zoomIsFit(iZTo)) v.Photos().WantDetail(Cur());
                break;
                }
            iLastTapT = aT;
            iLastTapPt = aPt;
            if (iInfoY > 0) { iInfoFrom = iInfoY; iInfoTo = 0; iInfoAnim.Start(aT, 220000); break; }
            iPendingTapT = aT;
            iPendingTapPt = aPt;
            break;
            }
        if (iMode == 1)
            {
            // glide on after a flick
            iFlingVX = vx;
            iFlingVY = vy;
            iFlingT = aT;
            if (!iFlingVX && !iFlingVY) iStillSince = aT;
            }
        else if (iMode == 2)
            {
            TInt d = swipeDecision(iSwipeX, vx, v.W());
            if ((d < 0 && iPos == 0) || (d > 0 && iPos == iList.size() - 1)) d = 0;
            // d: -1 previous (photo moves right), +1 next
            iSwipeFrom = iSwipeX;
            iSwipeTo = d == 0 ? 0 : d > 0 ? -(v.W() + v.U(20)) : v.W() + v.U(20);
            iSwipeDir = d;
            iSwipeAnim.Start(aT, KSwipeAnimUs);
            }
        else if (iMode == 3)
            {
            if (iPullY > v.U(110) || vy > 900) { v.Pop(ETransFade); return; }
            if (iPullY > 0) { iPullFrom = iPullY; iPullAnim.Start(aT, 220000); }
            if (iInfoY > 0)
                {
                iInfoFrom = iInfoY;
                iInfoTo = (iInfoY > v.U(80) || vy < -600) ? v.H() / 2 : 0;
                iInfoAnim.Start(aT, 220000);
                if (iInfoTo) LoadInfo();
                }
            }
        else if (iMode == 6)
            {
            iInfoFrom = iInfoY;
            iInfoTo = iInfoY < v.H() / 2 - v.U(60) ? 0 : v.H() / 2;
            iInfoAnim.Start(aT, 200000);
            }
        iMode = 0;
        }
        break;
        }
    }

// ------------------------------------------------------------------ actions
enum { ESheetMore = 1, ESheetDelete, ESheetRename };
enum { EMoreSlideshow = 0, EMoreRename, EMoreHide, EMoreCopy, EMorePaste };

void CViewerScreen::Action(TInt aWhich)
    {
    CGalView& v = iView;
    switch (aWhich)
        {
    case 0: Share(); break;
    case 1: ToggleFav(); break;
    case 2: if (IsVideo(Cur())) PlayVideo(); else Edit(); break;
    case 3:
        iInfoFrom = iInfoY;
        iInfoTo = iInfoY > 0 ? 0 : v.H() / 2;
        if (iInfoTo) LoadInfo();
        iInfoAnim.Start(v.Now(), 240000);
        break;
    case 4:
        {
        TBuf<40> o;
        o.Copy(IsVideo(Cur()) ? _L("Delete Video") : _L("Delete Photo"));
        const TDesC* opts[1] = { &o };
        v.Sheet(this, ESheetDelete, _L("It stays in Recently Deleted for 30 days."), opts, 1, 1);
        }
        break;
        }
    }

void CViewerScreen::ToggleFav()
    {
    TInt cur = Cur();
    if (cur < 0) return;
    CGallery& g = iView.Gal();
    g.SetFlag(&cur, 1, kFlagFav, !g.HasFlag(cur, kFlagFav));
    }

void CViewerScreen::Share()
    {
    TFileName p;
    iView.Gal().PathOf(Cur(), p);
    RPointerArray<HBufC> paths;
    HBufC* b = p.Alloc();
    if (b) paths.Append(b);
    TRAPD(err, iView.ShareL(paths));
    if (err != KErrNone) iView.Toast(_L("Can't share this"));
    paths.ResetAndDestroy();
    }

void CViewerScreen::Edit()
    {
    CGalScreen* s = NULL;
    TRAPD(err, s = NewEditorL(iView, Cur()));
    if (err == KErrNone) iView.Push(s, ETransFade);
    else if (err == KErrNotReady) iView.Toast(_L("The photo is still opening"));
    else iView.Toast(_L("Not enough memory for the editor"));
    }

void CViewerScreen::PlayVideo()
    {
    CGalScreen* s = NULL;
    TRAPD(err, s = NewVideoScreenL(iView, Cur()));
    if (err == KErrNone) iView.Push(s, ETransFade);
    else iView.Toast(_L("This video can't be played"));
    }

void CViewerScreen::MoreSheet()
    {
    CGalView& v = iView;
    TBuf<24> o0(_L("Slideshow")), o1(_L("Rename")), o2(_L("Hide")), o3(_L("Copy Edits")), o4(_L("Paste Edits"));
    TInt cur = Cur();
    if (cur >= 0 && v.Gal().HasFlag(cur, kFlagHidden)) o2.Copy(_L("Unhide"));
    const TDesC* opts[5] = { &o0, &o1, &o2, &o3, &o4 };
    TInt n = 3;
    EditRecipe r;
    if (!IsVideo(cur))
        {
        if (v.Gal().LoadRecipe(cur, r)) n = 4;
        if (v.Gal().Clipboard(r)) { if (n == 3) opts[3] = &o4; n++; }
        }
    v.Sheet(this, ESheetMore, KNullDesC, opts, n);
    }

void CViewerScreen::SheetChosen(TInt aSheet, TInt aOption)
    {
    CGalView& v = iView;
    TInt cur = Cur();
    if (aOption < 0 || cur < 0) return;
    if (aSheet == ESheetDelete)
        {
        TInt n = 0;
        TRAPD(err, n = v.Gal().DeleteL(&cur, 1));
        if (err != KErrNone || !n) { v.Toast(_L("Can't delete, the file is in use")); return; }
        // the library notifies a change; RemapList drops it from our list
        return;
        }
    if (aSheet != ESheetMore) return;
    // option numbers follow MoreSheet's order
    EditRecipe r;
    TBool hasRecipe = !IsVideo(cur) && v.Gal().LoadRecipe(cur, r);
    TInt opt = aOption;
    if (opt == 3 && !hasRecipe) opt = EMorePaste;
    switch (opt)
        {
    case EMoreSlideshow:
        iSlideshow = ETrue;
        iBars = EFalse;
        iBarsAnim.Start(v.Now(), 200000);
        iNextSlide = v.Now() + KSlideUs;
        break;
    case EMoreRename:
        {
        TFileName p;
        v.Gal().PathOf(cur, p);
        TParsePtrC pp(p);
        TBuf<128> name;
        name.Copy(pp.Name().Left(128));
        TBool ok = EFalse;
        TRAPD(err, ok = v.AskTextL(_L("Name"), name));
        if (err != KErrNone || !ok) break;
        TInt r2 = v.Gal().Rename(cur, name);
        if (r2 == KErrAlreadyExists) v.Toast(_L("A file with that name is already here"));
        else if (r2 == KErrBadName) v.Toast(_L("That name can't be used"));
        else if (r2 != KErrNone) v.Toast(_L("Can't rename, the file is in use"));
        }
        break;
    case EMoreHide:
        {
        TBool hidden = v.Gal().HasFlag(cur, kFlagHidden);
        v.Gal().SetFlag(&cur, 1, kFlagHidden, !hidden);
        v.Toast(hidden ? _L("Shown in Photos again") : _L("Hidden. Find it in Albums, Hidden"));
        }
        break;
    case EMoreCopy:
        if (hasRecipe) { v.Gal().SetClipboard(r); v.Toast(_L("Edits copied")); }
        break;
    case EMorePaste:
        {
        EditRecipe clip;
        if (!v.Gal().Clipboard(clip)) break;
        // paste opens the editor with the edits applied, so they can be checked before saving
        EditRecipe mine;
        clearRecipe(mine);
        v.Gal().LoadRecipe(cur, mine);
        pasteRecipe(clip, mine);
        TFileName p;
        v.Gal().PathOf(cur, p);
        TRAPD(err, v.Gal().SaveRecipeL(p, mine));
        if (err == KErrNone) Edit();
        }
        break;
        }
    }

