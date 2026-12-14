// scr_albums: the Albums tab. Two columns of album cards (cover, name, count), then
// Media Types (Videos) and Utilities (Hidden, Recently Deleted) as rows.
#include "screens.h"
#include "../core/media.h"

using namespace gl;

class CAlbumsScreen : public CGalScreen
    {
public:
    CAlbumsScreen(CGalView& aView) : CGalScreen(aView), iPressed(-1) {}
    void Build();
    void Draw(TUiPainter& aP);
    TBool Animate(TInt64 aNow) { return iScroll.Step(aNow); }
    void Touch(TInt aFinger, TInt aType, const TPoint& aPt, TInt64 aT);
    void GalleryChanged(TInt aWhat) { if (aWhat & (EGalLibrary | EGalFlags | EGalTrash)) Build(); }
    TBool Tabs() const { return ETrue; }
    TBool Busy() const { return iDown || iScroll.Moving(); }
    TBool Back();
private:
    enum { ERowVideos = 1000, ERowFav, ERowHidden, ERowTrash, ERowSettings };
    TInt Top() const { return iView.U(52); }
    TInt ViewH() const { return iView.H() - iView.TabBarH() - Top(); }
    TInt CardW() const { return (iView.W() - iView.U(16) * 3) / 2; }
    TInt CardH() const { return CardW() + iView.U(48); }
    TInt GridH() const { return ((iAlbums.size() + 1) / 2) * (CardH() + iView.U(8)); }
    TInt RowsY() const { return iView.U(48) + GridH() + iView.U(16); }
    TInt Hit(const TPoint& aPt) const;
    void Open(TInt aWhat);
    Vec<Album> iAlbums;
    TInt iVideos, iFav, iHidden;
    TScroller iScroll;
    TBool iDown, iMoved, iStopped;
    TPoint iDownPt;
    TInt iPressed;
    };

CGalScreen* NewAlbumsScreenL(CGalView& aView)
    {
    CAlbumsScreen* s = new (ELeave) CAlbumsScreen(aView);
    s->Build();
    return s;
    }

void CAlbumsScreen::Build()
    {
    Library& lib = iView.Gal().Lib();
    lib.albums(iAlbums);
    // hidden photos do not count towards an album's cover
    Vec<int> l;
    lib.listAll(l, kVideo);
    iVideos = l.size();
    lib.listFlags(kFlagFav, l);
    iFav = l.size();
    lib.listFlags(kFlagHidden, l);
    iHidden = l.size();
    TInt total = RowsY() + iView.U(56) * 7 + iView.U(80);
    iScroll.SetMax(total - ViewH());
    }

TBool CAlbumsScreen::Back()
    {
    if (iScroll.Pos() > 0) { iScroll.AnimateTo(0, iView.Now()); iView.Redraw(); return ETrue; }
    return EFalse;
    }

void CAlbumsScreen::Draw(TUiPainter& aP)
    {
    CGalView& v = iView;
    Library& lib = v.Gal().Lib();
    TInt top = Top();
    TInt bottom = v.H() - v.TabBarH();
    aP.Rect(0, top, v.W(), bottom, KUiBg);
    TInt y0 = top - iScroll.Pos();
    aP.Text(v.U(16), y0 + v.U(14), _L("My Albums"), KUiFg, v.U(20), ETrue);
    TInt cw = CardW(), ch = CardH();
    for (TInt i = 0; i < iAlbums.size(); i++)
        {
        TInt x = v.U(16) + (i % 2) * (cw + v.U(16));
        TInt y = y0 + v.U(48) + (i / 2) * (ch + v.U(8));
        if (y + ch < top || y > bottom) continue;
        const Album& a = iAlbums[i];
        v.DrawThumb(aP, a.cover, x, y, cw, cw, ETrue, ETrue);
        if (iPressed == i) v.Veil(aP.Gc(), TRect(x, y, x + cw, y + cw), ETrue);
        const wch* n = lib.albumName(a.id);
        TPtrC name((const TText*)n, wlen(n));
        aP.TextFit(x, y + cw + v.U(6), name, KUiFg, v.U(15), cw);
        TBuf<16> c;
        c.AppendNum(a.count);
        aP.Text(x, y + cw + v.U(26), c, KUiSub, v.U(14));
        }
    // rows
    TInt ry = y0 + RowsY();
    aP.Text(v.U(16), ry, _L("Media Types"), KUiFg, v.U(20), ETrue);
    ry += v.U(40);
    _LIT(KRVideos, "Videos");
    _LIT(KRFav, "Favourites");
    _LIT(KRHidden, "Hidden");
    _LIT(KRTrash, "Recently Deleted");
    _LIT(KRSettings, "Album settings");
    struct TRow { TInt id; TInt icon; const TDesC* name; TInt count; };
    TRow rows[5] = {
        { ERowVideos, EIcVideo, &KRVideos, iVideos },
        { ERowFav, EIcHeart, &KRFav, iFav },
        { ERowHidden, EIcHidden, &KRHidden, iHidden },
        { ERowTrash, EIcTrash, &KRTrash, v.Gal().Trash().count() },
        { ERowSettings, EIcGear, &KRSettings, -1 } };
    for (TInt i = 0; i < 5; i++)
        {
        if (i == 2)
            {
            ry += v.U(16);
            aP.Text(v.U(16), ry, _L("Utilities"), KUiFg, v.U(20), ETrue);
            ry += v.U(40);
            }
        TInt h = v.U(52);
        if (iPressed == rows[i].id) aP.Rect(0, ry, v.W(), ry + h, 0x1C1C1E);
        aP.Icon(rows[i].icon, v.U(32), ry + h / 2, v.U(22), KUiAcc);
        aP.Text(v.U(60), ry + (h - v.U(17)) / 2, *rows[i].name, KUiFg, v.U(17));
        TBuf<16> c;
        if (rows[i].count >= 0) c.AppendNum(rows[i].count);
        TInt cw2 = aP.Width(c, v.U(16));
        aP.Text(v.W() - v.U(36) - cw2, ry + (h - v.U(16)) / 2, c, KUiSub, v.U(16));
        aP.Icon(EIcNext, v.W() - v.U(20), ry + h / 2, v.U(12), KUiDim);
        aP.Rect(v.U(60), ry + h - 1, v.W(), ry + h, KUiLine);
        ry += h;
        }
    v.TopBar(aP, _L("Albums"), EFalse, KNullDesC);
    }

TInt CAlbumsScreen::Hit(const TPoint& aPt) const
    {
    CGalView& v = iView;
    if (aPt.iY < Top() || aPt.iY >= v.H() - v.TabBarH()) return -1;
    TInt y = aPt.iY - Top() + iScroll.Pos();
    TInt cw = CardW(), ch = CardH();
    if (y >= v.U(48) && y < v.U(48) + GridH())
        {
        TInt row = (y - v.U(48)) / (ch + v.U(8));
        TInt col = aPt.iX < v.W() / 2 ? 0 : 1;
        TInt i = row * 2 + col;
        return i < iAlbums.size() ? i : -1;
        }
    TInt ry = RowsY() + v.U(40);
    TInt h = v.U(52);
    TInt ids[5] = { ERowVideos, ERowFav, ERowHidden, ERowTrash, ERowSettings };
    for (TInt i = 0; i < 5; i++)
        {
        if (i == 2) ry += v.U(56);
        if (y >= ry && y < ry + h) return ids[i];
        ry += h;
        }
    (void)cw;
    return -1;
    }

void CAlbumsScreen::Open(TInt aWhat)
    {
    CGalScreen* s = NULL;
    TInt err = KErrNone;
    if (aWhat == ERowTrash) { TRAP(err, s = NewTrashScreenL(iView)); }
    else if (aWhat == ERowSettings) { TRAP(err, s = NewSettingsScreenL(iView)); }
    else
        {
        TInt album = aWhat == ERowVideos ? KAlbumVideos : aWhat == ERowFav ? KAlbumFavourites :
                     aWhat == ERowHidden ? KAlbumHidden : iAlbums[aWhat].id;
        TRAP(err, s = NewGridScreenL(iView, album, EFalse));
        }
    if (err == KErrNone && s) iView.Push(s);
    }

void CAlbumsScreen::Touch(TInt aFinger, TInt aType, const TPoint& aPt, TInt64 aT)
    {
    if (aFinger) return;
    CGalView& v = iView;
    switch (aType)
        {
    case ETouchDown:
        iDown = ETrue;
        iMoved = EFalse;
        iDownPt = aPt;
        iStopped = iScroll.Down(aT, aPt.iY);
        iPressed = iStopped ? -1 : Hit(aPt);
        break;
    case ETouchMove:
        if (!iMoved && (Abs(aPt.iY - iDownPt.iY) > v.U(8) || Abs(aPt.iX - iDownPt.iX) > v.U(8)))
            { iMoved = ETrue; iPressed = -1; }
        if (iMoved) iScroll.Drag(aT, aPt.iY);
        break;
    case ETouchUp:
        iDown = EFalse;
        if (iMoved) iScroll.Up(aT, aPt.iY);
        else if (iPressed >= 0 && Hit(aPt) == iPressed) Open(iPressed);
        iPressed = -1;
        break;
        }
    }
