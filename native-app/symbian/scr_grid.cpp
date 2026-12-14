// scr_grid: the photo grid. Used for the Photos tab (everything, newest first, in day
// sections), Favourites, each album, Videos and Hidden.
//  - one finger scrolls with momentum; tap opens the viewer; press and hold starts
//    selecting (then taps add / remove, a drag across cells selects a run)
//  - two fingers pinch between 3, 4, 6 and 10 per row (10 groups by month)
//  - a date handle on the right edge jumps through years of photos
#include "screens.h"
#include "ui_log.h"
#include "../core/media.h"

using namespace gl;

_LIT(KSelect, "Select");
_LIT(KCancelT, "Cancel");
_LIT(KPhotosT, "Photos");
_LIT(KFavT, "Favourites");
_LIT(KVideosT, "Videos");
_LIT(KHiddenT, "Hidden");

static const TInt KColSteps[] = { 3, 4, 6, 10 };
static const TInt KColStepN = 4;

static void Ascii(TDes& aOut, const char* aIn)
    {
    aOut.Copy(TPtrC8((const TUint8*)aIn).Left(aOut.MaxLength()));
    }

class CGridScreen : public CGalScreen
    {
public:
    CGridScreen(CGalView& aView, TInt aAlbum, TBool aRoot);
    ~CGridScreen();
    void ConstructL();
    void Draw(TUiPainter& aP);
    TBool Animate(TInt64 aNow);
    void Touch(TInt aFinger, TInt aType, const TPoint& aPt, TInt64 aT);
    void SheetChosen(TInt aSheet, TInt aOption);
    void GalleryChanged(TInt aWhat);
    void ThumbReady(u64 aKey) { (void)aKey; }
    TBool Tabs() const { return iRoot && !iSelecting; }
    TBool Busy() const { return iFingerDown || iScroll.Moving() || iScrubShowing; }
    TBool Moving() const { return iScroll.Fast() || iScrubbing; }
    void Activated();
    void Deactivated() {}
    TBool Idle();
    TBool Back();
private:
    void Rebuild(TBool aKeepAnchor);
    void Relayout(TInt aAnchorPos, TInt aAnchorScreenY);
    TInt Top() const { return iView.U(52); }
    TInt Bottom() const { return iView.H() - ((iRoot || iSelecting) ? iView.TabBarH() : 0); }
    TInt ViewH() const { return Bottom() - Top(); }
    void Title(TDes& aOut) const;
    void DrawSelectBar(TUiPainter& aP);
    void DrawScrubber(TUiPainter& aP, TInt64 aNow);
    TInt HitPos(const TPoint& aPt) const;
    void Open(TInt aPos);
    void ToggleSel(TInt aPos, TBool aOn);
    TInt SelCount() const { return iSelN; }
    void Selected(RArray<TInt>& aItems) const;
    void EndSelect();
    void SelectAction(TInt aWhich);
    void SetCols(TInt aStep, TInt aAnchorPos, TInt aAnchorY);
    TBool ScrubVisible() const { return iLayout.total() > ViewH() * 4; }
    TInt ScrubY() const;

    TInt iAlbum;
    TBool iRoot;
    Vec<int> iList;
    GridLayout iLayout;
    TInt iColStep;
    TInt iGroup;
    TScroller iScroll;
    // touch
    TBool iFingerDown;
    TPoint iDownPt;
    TPoint iLastPt;
    TInt64 iDownT;
    TBool iMoved;
    TBool iStoppedFling;
    TBool iLongDone;
    TInt iPressedPos;
    TInt iBarPressed;        // top bar 0/1, select bar 0..3, -1
    // pinch
    TBool iPinch;
    TPoint iF[2];
    TInt iPinchD0;
    // selection
    TBool iSelecting;
    Vec<u8> iSel;
    TInt iSelN;
    TBool iSelDrag;          // dragging across cells after a hold
    TBool iSelDragOn;
    TInt iSelLast;
    // date handle
    TBool iScrubbing;
    TBool iScrubShowing;
    TInt64 iScrubUntil;
    TInt iScrubGrab;
    TInt iTodayY, iTodayM, iTodayD;
    TInt iPrefetch;
    };

CGalScreen* NewGridScreenL(CGalView& aView, TInt aAlbum, TBool aRoot)
    {
    CGridScreen* s = new (ELeave) CGridScreen(aView, aAlbum, aRoot);
    CleanupStack::PushL(s);
    s->ConstructL();
    CleanupStack::Pop(s);
    return s;
    }

CGridScreen::CGridScreen(CGalView& aView, TInt aAlbum, TBool aRoot)
    : CGalScreen(aView), iAlbum(aAlbum), iRoot(aRoot), iColStep(1), iPressedPos(-1), iBarPressed(-1)
    {
    }

CGridScreen::~CGridScreen()
    {
    }

void CGridScreen::ConstructL()
    {
    iColStep = iView.Gal().Setting(_L8("gridcols"), 1);
    if (iColStep < 0 || iColStep >= KColStepN) iColStep = 1;
    Rebuild(EFalse);
    }

void CGridScreen::Title(TDes& aOut) const
    {
    switch (iAlbum)
        {
    case KAlbumAll: aOut.Copy(KPhotosT); break;
    case KAlbumFavourites: aOut.Copy(KFavT); break;
    case KAlbumVideos: aOut.Copy(KVideosT); break;
    case KAlbumHidden: aOut.Copy(KHiddenT); break;
    default:
        {
        Library& lib = iView.Gal().Lib();
        if (iAlbum >= 0 && iAlbum < lib.albumCount())
            {
            const wch* n = lib.albumName(iAlbum);
            aOut.Copy(TPtrC((const TText*)n, wlen(n)).Left(aOut.MaxLength()));
            }
        else aOut.Copy(KPhotosT);
        }
        }
    }

void CGridScreen::Rebuild(TBool aKeepAnchor)
    {
    // remember which item sits at the top, to keep it there after the list changes
    u64 anchorKey = 0;
    TInt anchorY = 0;
    Library& lib = iView.Gal().Lib();
    if (aKeepAnchor && iList.size())
        {
        TInt first, last;
        if (iLayout.range(iScroll.Pos(), iScroll.Pos() + 1, first, last) && first < iList.size()
            && iList[first] < lib.count())
            {
            anchorKey = lib.pathKey(iList[first]);
            anchorY = iLayout.yOf(first) - iScroll.Pos();
            }
        }
    (void)anchorKey;
    switch (iAlbum)
        {
    case KAlbumAll: lib.listAll(iList); break;
    case KAlbumVideos: lib.listAll(iList, kVideo); break;
    case KAlbumHidden: lib.listFlags(kFlagHidden, iList); break;
    case KAlbumFavourites:
        {
        lib.listFlags(kFlagFav, iList);
        TInt n = 0;
        for (TInt i = 0; i < iList.size(); i++)
            if (!(lib.item(iList[i]).flags & kFlagHidden)) iList[n++] = iList[i];
        iList.resize(n);
        }
        break;
    default:
        if (iAlbum >= 0 && iAlbum < lib.albumCount()) lib.listAlbum(iAlbum, iList);
        else iList.clear();
        break;
        }
    iSel.resize(iList.size());
    for (TInt i = 0; i < iSel.size(); i++) iSel[i] = 0;
    iSelN = 0;
    TInt anchorPos = -1;
    if (anchorKey)
        for (TInt i = 0; i < iList.size(); i++)
            if (lib.pathKey(iList[i]) == anchorKey) { anchorPos = i; break; }
    Relayout(anchorPos, anchorY);
    TTime now;
    now.HomeTime();
    TDateTime dt = now.DateTime();
    iTodayY = dt.Year();
    iTodayM = dt.Month() + 1;
    iTodayD = dt.Day() + 1;
    }

void CGridScreen::Relayout(TInt aAnchorPos, TInt aAnchorScreenY)
    {
    TInt cols = KColSteps[iColStep];
    iGroup = cols >= 10 ? kGroupMonth : kGroupDay;
    Library& lib = iView.Gal().Lib();
    iLayout.build(lib, iList.data(), iList.size(), iView.W(), cols, cols >= 10 ? 1 : 2,
                  iView.U(cols >= 10 ? 40 : 46), iGroup, 0, iView.U(16));
    iView.Thumbs().SetCellSize(iLayout.cell());
    iScroll.SetMax(iLayout.total() - ViewH());
    if (aAnchorPos >= 0) iScroll.SetPos(iLayout.yOf(aAnchorPos) - aAnchorScreenY);
    }

void CGridScreen::Activated()
    {
    iView.Thumbs().SetCellSize(iLayout.cell());
    iView.Thumbs().Pause(EFalse);
    }

TBool CGridScreen::Back()
    {
    if (iSelecting) { EndSelect(); return ETrue; }
    if (iRoot && iScroll.Pos() > 0) { iScroll.AnimateTo(0, iView.Now()); iView.Redraw(); return ETrue; }
    return EFalse;
    }

void CGridScreen::GalleryChanged(TInt aWhat)
    {
    if (aWhat & (EGalLibrary | EGalFlags))
        {
        iSelecting = EFalse;
        Rebuild(ETrue);
        }
    }

// ------------------------------------------------------------------ drawing
void CGridScreen::Draw(TUiPainter& aP)
    {
    CGalView& v = iView;
    CFbsBitGc& gc = aP.Gc();
    Library& lib = v.Gal().Lib();
    TInt top = Top(), bottom = Bottom();
    aP.Rect(0, top, v.W(), bottom, KUiBg);
    TInt scroll = iScroll.Pos();
    TInt cell = iLayout.cell();
    // cells
    TInt first, last;
    TBool fetch = !iScroll.Fast();
    if (iLayout.range(scroll, scroll + ViewH(), first, last))
        {
        for (TInt p = first; p <= last && p < iList.size(); p++)
            {
            TInt x, y, w, h;
            iLayout.cellRect(p, x, y, w, h);
            y = y - scroll + top;
            if (y + h <= top || y >= bottom) continue;
            TInt item = iList[p];
            v.DrawThumb(aP, item, x, y, w, h, fetch);
            const MediaItem& m = lib.item(item);
            if (cell >= v.U(60))
                {
                if (m.kind == kVideo)
                    {
                    char buf[16];
                    TBuf<16> t;
                    if (m.durMs) { formatDuration(m.durMs, buf, sizeof(buf)); Ascii(t, buf); }
                    TInt tw = t.Length() ? aP.Width(t, v.U(11), ETrue) : 0;
                    aP.Icon(EIcPlay, x + w - tw - v.U(14), y + h - v.U(10), v.U(10), KUiFg);
                    if (tw) aP.Text(x + w - tw - v.U(4), y + h - v.U(16), t, KUiFg, v.U(11), ETrue);
                    }
                if ((m.flags & kFlagFav) && iAlbum != KAlbumFavourites)
                    aP.Icon(EIcHeartOn, x + v.U(10), y + h - v.U(10), v.U(11), KUiFg);
                if (m.flags & kFlagEdited)
                    aP.Icon(EIcEdit, x + w - v.U(10), y + v.U(10), v.U(10), KUiFg);
                }
            if (iSelecting)
                {
                TBool on = iSel[p] != 0;
                if (on) v.Veil(gc, TRect(x, y, x + w, y + h), EFalse);
                TInt r = Max(v.U(8), Min(v.U(11), cell / 6));
                TInt cx = x + w - r - v.U(4), cy = y + h - r - v.U(4);
                if (on)
                    {
                    aP.Circle(cx, cy, r + 1, KUiFg);
                    aP.Circle(cx, cy, r, KUiAcc);
                    aP.Icon(EIcCheck, cx, cy, r, KUiFg);
                    }
                else aP.Ring(cx, cy, r, KUiFg, 2);
                }
            else if (p == iPressedPos) v.Veil(gc, TRect(x, y, x + w, y + h), ETrue);
            }
        }
    // section headers (drawn after cells: the current one sticks to the top)
    for (TInt s = 0; s < iLayout.sections(); s++)
        {
        const Section& sec = iLayout.section(s);
        TInt hy = sec.y - scroll + top;
        TInt hh = iView.U(iGroup == kGroupMonth ? 40 : 46);
        if (hy + sec.h < top || hy > bottom) continue;
        TInt sy = hy;
        if (sy < top) sy = Min(top, hy + sec.h - hh);       // sticky header
        aP.Rect(0, sy, v.W(), sy + hh, KUiBg);
        char lab[48];
        sectionLabel(sec, iGroup, iTodayY, iTodayM, iTodayD, lab, sizeof(lab));
        TBuf<48> t;
        Ascii(t, lab);
        aP.Text(v.U(12), sy + (hh - v.U(17)) / 2, t, KUiFg, v.U(17), ETrue);
        }
    // empty states
    if (!iList.size())
        {
        TBuf<64> t;
        if (v.Gal().Scanning())
            {
            t.Copy(_L("Looking for photos"));
            if (v.Gal().ScanFound()) { t.Append(_L(", ")); t.AppendNum(v.Gal().ScanFound()); t.Append(_L(" found")); }
            }
        else if (iAlbum == KAlbumFavourites) t.Copy(_L("Tap the heart on a photo to add it here"));
        else if (iAlbum == KAlbumHidden) t.Copy(_L("No hidden photos"));
        else t.Copy(_L("No photos or videos yet"));
        aP.TextCentre(v.W() / 2, top + ViewH() / 2 - v.U(10), t, KUiSub, v.U(15));
        }
    // date handle
    DrawScrubber(aP, v.Now());
    // top bar
    TBuf<64> title;
    TBuf<16> right;
    if (iSelecting)
        {
        title.Num(iSelN);
        title.Append(iSelN == 1 ? _L(" selected") : _L(" selected"));
        if (!iSelN) title.Copy(_L("Select items"));
        right.Copy(KCancelT);
        }
    else
        {
        Title(title);
        if (iList.size()) right.Copy(KSelect);
        }
    v.TopBar(aP, title, !iRoot, right);
    if (v.Gal().Scanning() && iList.size())
        {
        // a thin line under the bar while the drives are searched
        TInt w = v.W() / 4;
        TInt x = (TInt)((v.Now() / 4000) % (v.W() + w)) - w;
        aP.Rect(Max(0, x), top - v.U(2), Min(v.W(), x + w), top, KUiAcc);
        }
    if (iSelecting) DrawSelectBar(aP);
    }

void CGridScreen::DrawSelectBar(TUiPainter& aP)
    {
    CGalView& v = iView;
    TInt y = v.H() - v.TabBarH();
    aP.Rect(0, y, v.W(), v.H(), KUiBar);
    aP.Rect(0, y, v.W(), y + 1, KUiLine);
    TInt icons[4] = { EIcShare, EIcHeart, EIcHidden, EIcTrash };
    if (iAlbum == KAlbumHidden) icons[2] = EIcPhotos;
    TInt bw = v.W() / 4;
    for (TInt i = 0; i < 4; i++)
        {
        TUint32 col = iSelN ? (i == 3 ? KUiErr : KUiAcc) : KUiDim;
        if (iBarPressed == 10 + i) aP.Rect(bw * i, y + 1, bw * (i + 1), v.H(), 0x1C1C1E);
        aP.Icon(icons[i], bw * i + bw / 2, y + v.TabBarH() / 2, v.U(24), col);
        }
    }

TInt CGridScreen::ScrubY() const
    {
    TInt range = ViewH() - iView.U(48);
    if (iScroll.Max() <= 0) return Top();
    return Top() + (TInt)((TInt64)iScroll.Pos() * range / iScroll.Max());
    }

void CGridScreen::DrawScrubber(TUiPainter& aP, TInt64 aNow)
    {
    if (!ScrubVisible()) { iScrubShowing = EFalse; return; }
    if (iScroll.Moving() || iScrubbing || (iFingerDown && iMoved && !iPinch)) iScrubUntil = aNow + 1200000;
    iScrubShowing = aNow < iScrubUntil;
    if (!iScrubShowing) return;
    CGalView& v = iView;
    TInt y = ScrubY();
    TInt x2 = v.W() - v.U(2);
    aP.RRect(x2 - v.U(30), y, x2, y + v.U(48), v.U(15), 0x3A3A3C);
    aP.Icon(EIcDown, x2 - v.U(15), y + v.U(16), v.U(10), KUiFg);
    aP.Icon(EIcDown, x2 - v.U(15), y + v.U(32), v.U(10), KUiFg);
    if (iScrubbing)
        {
        // the month under the handle
        TInt s = iLayout.sectionAt(iScroll.Pos());
        if (s >= 0)
            {
            Section sec = iLayout.section(s);
            char lab[48];
            sectionLabel(sec, kGroupMonth, iTodayY, iTodayM, iTodayD, lab, sizeof(lab));
            TBuf<48> t;
            Ascii(t, lab);
            TInt tw = aP.Width(t, v.U(15), ETrue);
            TInt bx = x2 - v.U(42) - tw - v.U(24);
            aP.RRect(bx, y + v.U(6), bx + tw + v.U(24), y + v.U(42), v.U(18), 0x2C2C2E);
            aP.Text(bx + v.U(12), y + v.U(15), t, KUiFg, v.U(15), ETrue);
            }
        }
    }

TBool CGridScreen::Animate(TInt64 aNow)
    {
    TBool more = iScroll.Step(aNow);
    // press and hold: start selecting
    if (iFingerDown && !iMoved && !iPinch && !iLongDone && !iScrubbing && aNow - iDownT > 450000
        && iBarPressed < 0)
        {
        iLongDone = ETrue;
        TInt p = HitPos(iDownPt);
        if (p >= 0)
            {
            if (!iSelecting) { iSelecting = ETrue; iScroll.SetMax(iLayout.total() - ViewH()); }
            iPressedPos = -1;
            ToggleSel(p, ETrue);
            iSelDrag = ETrue;
            iSelDragOn = ETrue;
            iSelLast = p;
            more = ETrue;
            }
        }
    if (iScrubShowing) more = ETrue;
    if (iView.Gal().Scanning()) more = ETrue;     // the moving line
    return more;
    }

TBool CGridScreen::Idle()
    {
    // fetch thumbnails a screen above and below, so a slow scroll never meets grey cells
    TInt scroll = iScroll.Pos();
    TInt first, last;
    if (!iLayout.range(Max(0, scroll - ViewH()), scroll + 2 * ViewH(), first, last)) return EFalse;
    CThumbs& th = iView.Thumbs();
    if (th.Pending() > 8) return EFalse;      // the decoder is busy; try again later
    TInt n = 0;
    for (TInt p = first; p <= last && p < iList.size() && n < 24; p++)
        if (!th.Get(iList[p], EFalse)) { th.Get(iList[p], ETrue); n++; }
    return EFalse;
    }

// ------------------------------------------------------------------ touch
TInt CGridScreen::HitPos(const TPoint& aPt) const
    {
    if (aPt.iY < Top() || aPt.iY >= Bottom()) return -1;
    TInt p = iLayout.hit(aPt.iX, aPt.iY - Top() + iScroll.Pos());
    return p < iList.size() ? p : -1;
    }

void CGridScreen::ToggleSel(TInt aPos, TBool aOn)
    {
    if (aPos < 0 || aPos >= iSel.size()) return;
    u8 v = aOn ? 1 : 0;
    if (iSel[aPos] == v) return;
    iSel[aPos] = v;
    iSelN += aOn ? 1 : -1;
    }

void CGridScreen::Selected(RArray<TInt>& aItems) const
    {
    for (TInt i = 0; i < iSel.size(); i++) if (iSel[i]) aItems.Append(iList[i]);
    }

void CGridScreen::EndSelect()
    {
    iSelecting = EFalse;
    for (TInt i = 0; i < iSel.size(); i++) iSel[i] = 0;
    iSelN = 0;
    iScroll.SetMax(iLayout.total() - ViewH());
    iView.Redraw();
    }

void CGridScreen::Open(TInt aPos)
    {
    if (aPos < 0 || aPos >= iList.size()) return;
    CGalScreen* s = NULL;
    TRAPD(err, s = NewViewerL(iView, iList, aPos));
    if (err == KErrNone) iView.Push(s, ETransFade);
    else iView.Toast(_L("Not enough memory to open this photo"));
    }

void CGridScreen::SetCols(TInt aStep, TInt aAnchorPos, TInt aAnchorY)
    {
    if (aStep < 0 || aStep >= KColStepN || aStep == iColStep) return;
    iColStep = aStep;
    Relayout(aAnchorPos, aAnchorY);
    iView.Gal().SetSetting(_L8("gridcols"), iColStep);
    iView.Redraw();
    }

void CGridScreen::Touch(TInt aFinger, TInt aType, const TPoint& aPt, TInt64 aT)
    {
    CGalView& v = iView;
    if (aFinger == 1)
        {
        // second finger: pinch to change the number per row
        if (aType == ETouchDown)
            {
            iPinch = ETrue;
            iScroll.Stop();
            iPressedPos = -1;
            iF[1] = aPt;
            TPoint d = iF[1] - iF[0];
            iPinchD0 = Max(1, Abs(d.iX) + Abs(d.iY));
            }
        else if (aType == ETouchMove && iPinch)
            {
            iF[1] = aPt;
            TPoint d = iF[1] - iF[0];
            TInt dist = Max(1, Abs(d.iX) + Abs(d.iY));
            TPoint mid((iF[0].iX + iF[1].iX) / 2, (iF[0].iY + iF[1].iY) / 2);
            TInt anchor = HitPos(mid);
            TInt anchorY = 0;
            if (anchor >= 0) anchorY = iLayout.yOf(anchor) - iScroll.Pos();
            if (dist * 100 > iPinchD0 * 135) { SetCols(iColStep - 1, anchor, anchorY); iPinchD0 = dist; }
            else if (dist * 100 < iPinchD0 * 74) { SetCols(iColStep + 1, anchor, anchorY); iPinchD0 = dist; }
            }
        else if (aType == ETouchUp) { /* the pinch ends when the first finger lifts */ }
        return;
        }
    switch (aType)
        {
    case ETouchDown:
        {
        iFingerDown = ETrue;
        iDownPt = iLastPt = iF[0] = aPt;
        iDownT = aT;
        iMoved = EFalse;
        iLongDone = EFalse;
        iPinch = EFalse;
        iSelDrag = EFalse;
        iBarPressed = -1;
        iStoppedFling = iScroll.Down(aT, aPt.iY);
        TInt which;
        if (v.TopBarHit(aPt, which)) { iBarPressed = which; break; }
        if (iSelecting && aPt.iY >= v.H() - v.TabBarH()) { iBarPressed = 10 + aPt.iX * 4 / v.W(); break; }
        // the date handle
        if (iScrubShowing && aPt.iX > v.W() - v.U(40) && aPt.iY >= ScrubY() - v.U(10) && aPt.iY < ScrubY() + v.U(58))
            {
            iScrubbing = ETrue;
            iScrubGrab = aPt.iY - ScrubY();
            iScroll.Stop();
            break;
            }
        if (!iStoppedFling) iPressedPos = HitPos(aPt);
        }
        break;
    case ETouchMove:
        iF[0] = aPt;
        if (iPinch) break;
        if (iBarPressed >= 0) break;
        if (iScrubbing)
            {
            TInt range = ViewH() - v.U(48);
            TInt y = aPt.iY - iScrubGrab - Top();
            if (range > 0) iScroll.SetPos((TInt)((TInt64)y * iScroll.Max() / range));
            break;
            }
        if (!iMoved && (Abs(aPt.iX - iDownPt.iX) > v.U(8) || Abs(aPt.iY - iDownPt.iY) > v.U(8)))
            {
            iMoved = ETrue;
            iPressedPos = -1;
            }
        if (iSelDrag)
            {
            // after a hold, dragging selects every cell between
            TInt p = HitPos(aPt);
            if (p >= 0 && p != iSelLast)
                {
                TInt a = Min(p, iSelLast), b = Max(p, iSelLast);
                for (TInt i = a; i <= b; i++) ToggleSel(i, iSelDragOn);
                iSelLast = p;
                }
            // near the edges the grid scrolls on by itself
            if (aPt.iY < Top() + v.U(40)) iScroll.SetPos(iScroll.Pos() - v.U(12));
            else if (aPt.iY > Bottom() - v.U(40)) iScroll.SetPos(iScroll.Pos() + v.U(12));
            break;
            }
        if (iMoved) iScroll.Drag(aT, aPt.iY);
        break;
    case ETouchUp:
        {
        iFingerDown = EFalse;
        TInt pressed = iPressedPos;
        iPressedPos = -1;
        if (iPinch) { iPinch = EFalse; break; }
        if (iScrubbing) { iScrubbing = EFalse; iScrubUntil = aT + 1200000; break; }
        if (iBarPressed >= 0)
            {
            TInt b = iBarPressed;
            iBarPressed = -1;
            TInt which;
            if (b < 10 && v.TopBarHit(aPt, which) && which == b)
                {
                if (b == 0 && !iRoot) v.Pop();
                else if (b == 1)
                    {
                    if (iSelecting) EndSelect();
                    else if (iList.size()) { iSelecting = ETrue; iScroll.SetMax(iLayout.total() - ViewH()); }
                    }
                }
            else if (b >= 10 && aPt.iY >= v.H() - v.TabBarH() && 10 + aPt.iX * 4 / v.W() == b)
                SelectAction(b - 10);
            break;
            }
        if (iSelDrag) { iSelDrag = EFalse; break; }
        if (iMoved) { iScroll.Up(aT, aPt.iY); break; }
        if (iLongDone || iStoppedFling) break;
        TInt p = HitPos(aPt);
        if (p < 0 || p != pressed) break;
        if (iSelecting) ToggleSel(p, !iSel[p]);
        else Open(p);
        }
        break;
        }
    }

// ------------------------------------------------------------------ selection actions
enum { ESheetDelete = 1, ESheetHide };

void CGridScreen::SelectAction(TInt aWhich)
    {
    if (!iSelN) return;
    CGalView& v = iView;
    RArray<TInt> items;
    Selected(items);
    switch (aWhich)
        {
    case 0:
        {
        RPointerArray<HBufC> paths;
        for (TInt i = 0; i < items.Count(); i++)
            {
            TFileName p;
            v.Gal().PathOf(items[i], p);
            HBufC* b = p.Alloc();
            if (b) paths.Append(b);
            }
        TRAPD(err, v.ShareL(paths));
        if (err != KErrNone) v.Toast(_L("Can't share these"));
        paths.ResetAndDestroy();
        }
        break;
    case 1:
        {
        // all favourite already: remove; otherwise add
        TBool allFav = ETrue;
        for (TInt i = 0; i < items.Count(); i++) if (!v.Gal().HasFlag(items[i], kFlagFav)) allFav = EFalse;
        v.Gal().SetFlag(&items[0], items.Count(), kFlagFav, !allFav);
        v.Toast(allFav ? _L("Removed from Favourites") : _L("Added to Favourites"));
        EndSelect();
        }
        break;
    case 2:
        {
        TBuf<64> t;
        TBool unhide = iAlbum == KAlbumHidden;
        t.Copy(unhide ? _L("Show these in Photos again?") : _L("Hidden photos only show in the Hidden album."));
        TBuf<32> o;
        o.Copy(unhide ? _L("Unhide ") : _L("Hide "));
        o.AppendNum(iSelN);
        o.Append(iSelN == 1 ? _L(" item") : _L(" items"));
        const TDesC* opts[1] = { &o };
        v.Sheet(this, ESheetHide, t, opts, 1);
        }
        break;
    case 3:
        {
        TBuf<64> t;
        t.Copy(_L("They stay in Recently Deleted for 30 days."));
        TBuf<32> o;
        o.Copy(_L("Delete "));
        o.AppendNum(iSelN);
        o.Append(iSelN == 1 ? _L(" item") : _L(" items"));
        const TDesC* opts[1] = { &o };
        v.Sheet(this, ESheetDelete, t, opts, 1, 1);
        }
        break;
        }
    items.Close();
    }

void CGridScreen::SheetChosen(TInt aSheet, TInt aOption)
    {
    if (aOption != 0) return;
    CGalView& v = iView;
    RArray<TInt> items;
    Selected(items);
    if (!items.Count()) { items.Close(); return; }
    if (aSheet == ESheetDelete)
        {
        TInt n = 0;
        TRAPD(err, n = v.Gal().DeleteL(&items[0], items.Count()));
        TBuf<48> t;
        if (err != KErrNone || n < items.Count())
            {
            t.Copy(_L("Deleted "));
            t.AppendNum(n);
            t.Append(_L(", some files are in use"));
            }
        else { t.AppendNum(n); t.Append(_L(" moved to Recently Deleted")); }
        v.Toast(t);
        }
    else if (aSheet == ESheetHide)
        {
        TBool unhide = iAlbum == KAlbumHidden;
        v.Gal().SetFlag(&items[0], items.Count(), kFlagHidden, !unhide);
        }
    items.Close();
    EndSelect();
    }
