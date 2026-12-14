// scr_settings: Albums > Album settings. Two switches ("Hide music covers and
// caches", "Show only albums I pick") and every album with its own show switch.
// A switch that ends up as the switches above would set it forgets the album's
// own choice, so changing the switches later still does the obvious thing.
#include "screens.h"
#include "../core/media.h"

using namespace gl;

class CSettingsScreen : public CGalScreen
    {
public:
    CSettingsScreen(CGalView& aView) : CGalScreen(aView), iPressed(-1) {}
    void Build();
    void Draw(TUiPainter& aP);
    TBool Animate(TInt64 aNow) { return iScroll.Step(aNow); }
    void Touch(TInt aFinger, TInt aType, const TPoint& aPt, TInt64 aT);
    void GalleryChanged(TInt aWhat) { if (aWhat & EGalLibrary) Build(); }
    TBool Busy() const { return iDown || iScroll.Moving(); }
private:
    enum { EJunk = 1000, EOnly, EBack };
    TInt Top() const { return iView.U(52); }
    TInt ViewH() const { return iView.H() - Top(); }
    TInt SwitchH() const { return iView.U(72); }
    TInt RowH() const { return iView.U(60); }
    TInt ListY() const { return iView.U(16) + SwitchH() * 2 + iView.U(56); }
    TInt Hit(const TPoint& aPt) const;
    void Toggle(TInt aWhat);
    void DrawSwitch(TUiPainter& aP, TInt aRight, TInt aCy, TBool aOn);
    Vec<Album> iAlbums;
    TScroller iScroll;
    TBool iDown, iMoved, iStopped;
    TPoint iDownPt;
    TInt iPressed;
    };

CGalScreen* NewSettingsScreenL(CGalView& aView)
    {
    CSettingsScreen* s = new (ELeave) CSettingsScreen(aView);
    s->Build();
    return s;
    }

void CSettingsScreen::Build()
    {
    iView.Gal().Lib().allAlbums(iAlbums);
    TInt total = ListY() + iAlbums.size() * RowH() + iView.U(40);
    iScroll.SetMax(total - ViewH());
    }

void CSettingsScreen::DrawSwitch(TUiPainter& aP, TInt aRight, TInt aCy, TBool aOn)
    {
    CGalView& v = iView;
    TInt w = v.U(50), h = v.U(30);
    TInt x = aRight - w, y = aCy - h / 2;
    aP.RRect(x, y, x + w, y + h, h / 2, aOn ? 0x30D158 : 0x39393D);
    TInt r = h / 2 - v.U(2);
    aP.Circle(aOn ? x + w - h / 2 : x + h / 2, aCy, r, KUiFg);
    }

void CSettingsScreen::Draw(TUiPainter& aP)
    {
    CGalView& v = iView;
    CGallery& g = v.Gal();
    Library& lib = g.Lib();
    const AlbumPrefs& pr = g.Prefs();
    TInt top = Top();
    aP.Rect(0, top, v.W(), v.H(), KUiBg);
    TInt y = top - iScroll.Pos() + v.U(16);
    TInt right = v.W() - v.U(16);
    TInt textW = right - v.U(66) - v.U(16);

    // the two switches, on a card
    aP.RRect(v.U(12), y, v.W() - v.U(12), y + SwitchH() * 2, v.U(12), KUiCard);
    struct TSw { TInt id; const TDesC* title; const TDesC* sub; TBool on; };
    _LIT(KJunkT, "Hide music covers and caches");
    _LIT(KJunkS, "Song covers, app caches and thumbnails");
    _LIT(KOnlyT, "Show only albums I pick");
    _LIT(KOnlyS, "Turn albums on below; the rest stay hidden");
    TSw sw[2] = { { EJunk, &KJunkT, &KJunkS, pr.hideJunk }, { EOnly, &KOnlyT, &KOnlyS, pr.onlyPicked } };
    for (TInt i = 0; i < 2; i++)
        {
        TInt sy = y + i * SwitchH();
        if (iPressed == sw[i].id) aP.Rect(v.U(12), sy, v.W() - v.U(12), sy + SwitchH(), 0x2A2A2E);
        aP.TextFit(v.U(28), sy + v.U(14), *sw[i].title, KUiFg, v.U(16), textW + v.U(16));
        aP.TextFit(v.U(28), sy + v.U(40), *sw[i].sub, KUiSub, v.U(13), textW + v.U(16));
        DrawSwitch(aP, right - v.U(12), sy + SwitchH() / 2, sw[i].on);
        if (i == 0) aP.Rect(v.U(28), sy + SwitchH() - 1, v.W() - v.U(12), sy + SwitchH(), KUiLine);
        }

    // every album
    TInt ly = top - iScroll.Pos() + ListY();
    aP.Text(v.U(16), ly - v.U(36), _L("Albums"), KUiFg, v.U(20), ETrue);
    TInt bottom = v.H();
    for (TInt i = 0; i < iAlbums.size(); i++)
        {
        TInt ry = ly + i * RowH();
        if (ry + RowH() < top || ry > bottom) continue;
        const Album& a = iAlbums[i];
        if (iPressed == i) aP.Rect(0, ry, v.W(), ry + RowH(), 0x1C1C1E);
        TInt ts = v.U(44);
        v.DrawThumb(aP, a.cover, v.U(16), ry + (RowH() - ts) / 2, ts, ts, ETrue, ETrue);
        const wch* n = lib.albumName(a.id);
        TPtrC name((const TText*)n, wlen(n));
        TBool on = lib.albumShown(a.id);
        aP.TextFit(v.U(72), ry + v.U(10), name, on ? KUiFg : KUiDim, v.U(16), textW - v.U(8));
        TBuf<48> sub;
        sub.AppendNum(a.count);
        sub.Append(a.count == 1 ? _L(" item") : _L(" items"));
        if (lib.albumJunk(a.id)) sub.Append(_L(", music or cache"));
        aP.TextFit(v.U(72), ry + v.U(32), sub, KUiSub, v.U(13), textW - v.U(8));
        DrawSwitch(aP, right, ry + RowH() / 2, on);
        aP.Rect(v.U(72), ry + RowH() - 1, v.W(), ry + RowH(), KUiLine);
        }
    if (!iAlbums.size())
        aP.Text(v.U(16), ly + v.U(8), _L("No albums yet"), KUiSub, v.U(15));

    v.TopBar(aP, _L("Album settings"), ETrue, KNullDesC);
    }

TInt CSettingsScreen::Hit(const TPoint& aPt) const
    {
    CGalView& v = iView;
    if (aPt.iY < Top()) { TInt w; return v.TopBarHit(aPt, w) && w == 0 ? EBack : -1; }
    TInt y = aPt.iY - Top() + iScroll.Pos();
    TInt sy = v.U(16);
    if (y >= sy && y < sy + SwitchH()) return EJunk;
    if (y >= sy + SwitchH() && y < sy + SwitchH() * 2) return EOnly;
    TInt ly = ListY();
    if (y >= ly)
        {
        TInt i = (y - ly) / RowH();
        if (i < iAlbums.size()) return i;
        }
    return -1;
    }

void CSettingsScreen::Toggle(TInt aWhat)
    {
    CGallery& g = iView.Gal();
    AlbumPrefs& pr = g.Prefs();
    Library& lib = g.Lib();
    if (aWhat == EJunk) pr.hideJunk = !pr.hideJunk;
    else if (aWhat == EOnly) pr.onlyPicked = !pr.onlyPicked;
    else if (aWhat >= 0 && aWhat < iAlbums.size())
        {
        TInt id = iAlbums[aWhat].id;
        const wch* n = lib.albumName(id);
        TInt len = wlen(n);
        TBool want = !lib.albumShown(id);
        TBool byDefault = !pr.onlyPicked && !(pr.hideJunk && lib.albumJunk(id));
        pr.setChoice(n, len, want == byDefault ? -1 : (want ? 1 : 0));
        }
    else return;
    g.PrefsChanged();          // the Albums tab and grids rebuild; so does this list
    iView.Redraw();
    }

void CSettingsScreen::Touch(TInt aFinger, TInt aType, const TPoint& aPt, TInt64 aT)
    {
    if (aFinger) return;
    CGalView& v = iView;
    switch (aType)
        {
    case ETouchDown:
        iDown = ETrue;
        iMoved = EFalse;
        iDownPt = aPt;
        iStopped = aPt.iY >= Top() && iScroll.Down(aT, aPt.iY);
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
        else if (iPressed >= 0 && Hit(aPt) == iPressed)
            {
            if (iPressed == EBack) { iPressed = -1; v.Pop(); return; }
            Toggle(iPressed);
            }
        iPressed = -1;
        break;
        }
    v.Redraw();
    }
