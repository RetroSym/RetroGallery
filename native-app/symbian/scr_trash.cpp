// scr_trash: Recently Deleted. A grid of pictures like the gallery's, newest first, each with the
// days left before it goes for good. Tap rows to pick some; Recover puts them back where they were, Delete removes
// them for good (after a red confirm). With nothing picked, the buttons act on all.
#include "screens.h"
#include "../core/trash.h"
#include "../core/media.h"

using namespace gl;

class CTrashScreen : public CGalScreen
    {
public:
    CTrashScreen(CGalView& aView) : CGalScreen(aView), iPressed(-1), iBarPressed(-1) {}
    void Build();
    void Draw(TUiPainter& aP);
    TBool Animate(TInt64 aNow) { return iScroll.Step(aNow); }
    void Touch(TInt aFinger, TInt aType, const TPoint& aPt, TInt64 aT);
    void SheetChosen(TInt aSheet, TInt aOption);
    void GalleryChanged(TInt aWhat) { if (aWhat & EGalTrash) Build(); }
    TBool Busy() const { return iDown || iScroll.Moving(); }
private:
    TInt Top() const { return iView.U(52); }
    TInt Bottom() const { return iView.H() - iView.U(56); }
    TInt Gap() const { return iView.U(2); }
    TInt Cell() const { return (iView.W() - 3 * Gap()) / 4; }
    TInt RowH() const { return Cell() + Gap(); }
    TInt Rows() const { return (iOrder.size() + 3) / 4; }
    TInt Hit(const TPoint& aPt) const;
    void Chosen(Vec<int>& aOut) const;
    TInt iSelN;
    Vec<int> iOrder;
    Vec<u8> iSel;
    TScroller iScroll;
    TBool iDown, iMoved, iStopped;
    TPoint iDownPt;
    TInt iPressed;
    TInt iBarPressed;
    };

CGalScreen* NewTrashScreenL(CGalView& aView)
    {
    CTrashScreen* s = new (ELeave) CTrashScreen(aView);
    s->Build();
    return s;
    }

void CTrashScreen::Build()
    {
    iView.Gal().Trash().order(iOrder);
    iSel.resize(iOrder.size());
    for (TInt i = 0; i < iSel.size(); i++) iSel[i] = 0;
    iSelN = 0;
    iScroll.SetMax(iView.U(56) + Rows() * RowH() - (Bottom() - Top()));
    }

void CTrashScreen::Chosen(Vec<int>& aOut) const
    {
    aOut.clear();
    for (TInt i = 0; i < iOrder.size(); i++)
        if (iSel[i] || !iSelN) aOut.push(iOrder[i]);
    }

void CTrashScreen::Draw(TUiPainter& aP)
    {
    CGalView& v = iView;
    Trash& tr = v.Gal().Trash();
    TInt top = Top(), bottom = Bottom();
    aP.Rect(0, top, v.W(), bottom, KUiBg);
    TInt y = top - iScroll.Pos();
    aP.Wrap(_L("Items show the days left before they are deleted for good. That can take up to 30 days."),
            v.U(16), y + v.U(10), v.W() - v.U(32), v.U(13), KUiSub, 2, EFalse, v.U(18), ETrue);
    y += v.U(56);
    TTime now;
    now.UniversalTime();
    i64 secs = now.Int64() / 1000000;
    TInt rh = RowH(), cell = Cell(), gap = Gap();
    CThumbs& th = v.Thumbs();
    for (TInt i = 0; i < iOrder.size(); i++)
        {
        TInt x = (i % 4) * (cell + gap);
        TInt cy = y + (i / 4) * rh;
        if (cy + cell < top || cy > bottom) continue;
        const TrashEntry& e = tr.at(iOrder[i]);
        CFbsBitmap* b = th.GetTrash(iOrder[i], ETrue);
        if (b)
            {
            TSize s = b->SizeInPixels();
            if (s.iWidth == cell && s.iHeight == cell) aP.Gc().BitBlt(TPoint(x, cy), b);
            else if (s.iWidth >= cell && s.iHeight >= cell)
                aP.Gc().BitBlt(TPoint(x, cy), b, TRect(TPoint((s.iWidth - cell) / 2, (s.iHeight - cell) / 2), TSize(cell, cell)));
            else aP.Gc().DrawBitmap(TRect(TPoint(x, cy), TSize(cell, cell)), b);
            }
        else
            {
            aP.Rect(x, cy, x + cell, cy + cell, KUiCell);
            aP.Icon(th.TrashFailed(iOrder[i]) ? EIcPhotos : EIcVideo, x + cell / 2, cy + cell / 2, cell / 3, KUiDim);
            }
        TBool isVid = EFalse;
        const char* nm = pathName(e.original);
        TInt nl = User::StringLength((const TUint8*)nm);
        TBuf<8> ext;
        for (TInt k = nl - 1; k >= 0 && nl - k <= 5; k--)
            if (nm[k] == '.') { ext.Copy(TPtrC8((const TUint8*)nm + k + 1, nl - k - 1)); break; }
        isVid = ext.CompareF(_L("mp4")) == 0 || ext.CompareF(_L("3gp")) == 0 || ext.CompareF(_L("mov")) == 0
                || ext.CompareF(_L("avi")) == 0 || ext.CompareF(_L("mkv")) == 0;
        if (isVid) aP.Icon(EIcPlay, x + cell - v.U(14), cy + cell - v.U(10), v.U(10), KUiFg);
        // days left, bottom left
        TBuf<12> dl;
        dl.AppendNum(tr.daysLeft(iOrder[i], secs));
        dl.Append('d');
        aP.Text(x + v.U(4), cy + cell - v.U(16), dl, KUiFg, v.U(11), ETrue);
        if (iPressed == i && !iSel[i]) v.Veil(aP.Gc(), TRect(x, cy, x + cell, cy + cell), EFalse);
        if (iSel[i])
            {
            v.Veil(aP.Gc(), TRect(x, cy, x + cell, cy + cell), EFalse);
            TInt r = Max(v.U(8), Min(v.U(11), cell / 6));
            TInt ccx = x + cell - r - v.U(4), ccy = cy + r + v.U(4);
            aP.Circle(ccx, ccy, r + 1, KUiFg);
            aP.Circle(ccx, ccy, r, KUiAcc);
            aP.Icon(EIcCheck, ccx, ccy, r, KUiFg);
            }
        }
    if (!iOrder.size())
        aP.TextCentre(v.W() / 2, top + (bottom - top) / 2, _L("Nothing here"), KUiSub, v.U(16));
    // bottom bar
    aP.Rect(0, bottom, v.W(), v.H(), KUiBar);
    aP.Rect(0, bottom, v.W(), bottom + 1, KUiLine);
    if (iOrder.size())
        {
        TBuf<24> a, b;
        a.Copy(iSelN ? _L("Recover") : _L("Recover all"));
        b.Copy(iSelN ? _L("Delete") : _L("Delete all"));
        TInt h = v.H() - bottom;
        if (iBarPressed == 0) aP.Rect(0, bottom + 1, v.W() / 2, v.H(), 0x1C1C1E);
        if (iBarPressed == 1) aP.Rect(v.W() / 2, bottom + 1, v.W(), v.H(), 0x1C1C1E);
        aP.TextCentre(v.W() / 4, bottom + (h - v.U(17)) / 2, a, KUiAcc, v.U(17));
        aP.TextCentre(v.W() * 3 / 4, bottom + (h - v.U(17)) / 2, b, KUiErr, v.U(17));
        }
    TBuf<32> title;
    if (iSelN) { title.AppendNum(iSelN); title.Append(_L(" selected")); }
    else title.Copy(_L("Recently Deleted"));
    v.TopBar(aP, title, ETrue, KNullDesC);
    }

TInt CTrashScreen::Hit(const TPoint& aPt) const
    {
    if (aPt.iY < Top() || aPt.iY >= Bottom()) return -1;
    TInt y = aPt.iY - Top() + iScroll.Pos() - iView.U(56);
    if (y < 0) return -1;
    TInt row = y / RowH();
    if (y - row * RowH() >= Cell()) return -1;
    TInt col = aPt.iX / (Cell() + Gap());
    if (col > 3 || aPt.iX - col * (Cell() + Gap()) >= Cell()) return -1;
    TInt i = row * 4 + col;
    return i < iOrder.size() ? i : -1;
    }

enum { ESheetRecover = 1, ESheetPurge };

void CTrashScreen::Touch(TInt aFinger, TInt aType, const TPoint& aPt, TInt64 aT)
    {
    if (aFinger) return;
    CGalView& v = iView;
    switch (aType)
        {
    case ETouchDown:
        {
        iDown = ETrue;
        iMoved = EFalse;
        iDownPt = aPt;
        iBarPressed = -1;
        iPressed = -1;
        TInt which;
        if (v.TopBarHit(aPt, which)) { iBarPressed = which == 0 ? 10 : -1; break; }
        if (aPt.iY >= Bottom()) { iBarPressed = aPt.iX < v.W() / 2 ? 0 : 1; break; }
        iStopped = iScroll.Down(aT, aPt.iY);
        if (!iStopped) iPressed = Hit(aPt);
        }
        break;
    case ETouchMove:
        if (iBarPressed >= 0) break;
        if (!iMoved && Abs(aPt.iY - iDownPt.iY) > v.U(8)) { iMoved = ETrue; iPressed = -1; }
        if (iMoved) iScroll.Drag(aT, aPt.iY);
        break;
    case ETouchUp:
        iDown = EFalse;
        if (iBarPressed >= 0)
            {
            TInt b = iBarPressed;
            iBarPressed = -1;
            TInt which;
            if (b == 10 && v.TopBarHit(aPt, which) && which == 0) { v.Pop(); break; }
            if (b < 2 && aPt.iY >= Bottom() && iOrder.size() && (aPt.iX < v.W() / 2 ? 0 : 1) == b)
                {
                TInt n = iSelN ? iSelN : iOrder.size();
                TBuf<64> t;
                TBuf<32> o;
                if (b == 0)
                    {
                    o.Copy(_L("Recover "));
                    o.AppendNum(n);
                    o.Append(n == 1 ? _L(" item") : _L(" items"));
                    const TDesC* opts[1] = { &o };
                    v.Sheet(this, ESheetRecover, KNullDesC, opts, 1);
                    }
                else
                    {
                    t.Copy(_L("This can't be undone."));
                    o.Copy(_L("Delete "));
                    o.AppendNum(n);
                    o.Append(n == 1 ? _L(" item for good") : _L(" items for good"));
                    const TDesC* opts[1] = { &o };
                    v.Sheet(this, ESheetPurge, t, opts, 1, 1);
                    }
                }
            break;
            }
        if (iMoved) { iScroll.Up(aT, aPt.iY); break; }
        if (iPressed >= 0 && Hit(aPt) == iPressed)
            {
            iSel[iPressed] = iSel[iPressed] ? 0 : 1;
            iSelN += iSel[iPressed] ? 1 : -1;
            }
        iPressed = -1;
        break;
        }
    }

void CTrashScreen::SheetChosen(TInt aSheet, TInt aOption)
    {
    if (aOption != 0) return;
    Vec<int> idx;
    Chosen(idx);
    if (!idx.size()) return;
    CGalView& v = iView;
    TInt n = 0;
    TInt err = KErrNone;
    if (aSheet == ESheetRecover) { TRAP(err, n = v.Gal().RestoreL(idx.data(), idx.size())); }
    else { TRAP(err, n = v.Gal().PurgeL(idx.data(), idx.size())); }
    TBuf<48> t;
    t.AppendNum(n);
    t.Append(aSheet == ESheetRecover ? _L(" recovered") : _L(" deleted for good"));
    if (err != KErrNone || n < idx.size()) t.Append(_L(", some failed"));
    v.Toast(t);
    Build();
    }
