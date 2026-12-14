// scr_trash: Recently Deleted. Newest first, each with the days left before it goes for
// good. Tap rows to pick some; Recover puts them back where they were, Delete removes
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
    TInt RowH() const { return iView.U(60); }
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
    iScroll.SetMax(iView.U(56) + iOrder.size() * RowH() - (Bottom() - Top()));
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
    TInt rh = RowH();
    for (TInt i = 0; i < iOrder.size(); i++, y += rh)
        {
        if (y + rh < top || y > bottom) continue;
        const TrashEntry& e = tr.at(iOrder[i]);
        if (iPressed == i || iSel[i]) aP.Rect(0, y, v.W(), y + rh, iSel[i] ? KUiTint : 0x1C1C1E);
        const char* nm = pathName(e.original);
        TBuf<80> name;
        HBufC* n16 = NULL;
        TRAP_IGNORE(n16 = UiFromUtf8L(nm));
        if (n16) { name.Copy(n16->Left(80)); delete n16; }
        TBool isVid = EFalse;
        TInt dot = name.LocateReverse('.');
        if (dot >= 0)
            {
            TPtrC ext = name.Mid(dot + 1);
            isVid = ext.CompareF(_L("mp4")) == 0 || ext.CompareF(_L("3gp")) == 0 || ext.CompareF(_L("mov")) == 0
                    || ext.CompareF(_L("avi")) == 0 || ext.CompareF(_L("mkv")) == 0;
            }
        aP.RRect(v.U(12), y + v.U(8), v.U(12) + rh - v.U(16), y + rh - v.U(8), v.U(6), KUiCard2);
        aP.Icon(isVid ? EIcVideo : EIcPhotos, v.U(12) + (rh - v.U(16)) / 2, y + rh / 2, v.U(18), KUiSub);
        TInt tx = v.U(12) + rh;
        aP.TextFit(tx, y + v.U(10), name, KUiFg, v.U(15), v.W() - tx - v.U(48));
        TBuf<48> sub;
        TInt d = tr.daysLeft(iOrder[i], secs);
        sub.AppendNum(d);
        sub.Append(d == 1 ? _L(" day left, ") : _L(" days left, "));
        char sz[16];
        formatSize(e.size, sz, sizeof(sz));
        TBuf<16> s16;
        s16.Copy(TPtrC8((const TUint8*)sz));
        sub.Append(s16);
        aP.Text(tx, y + v.U(32), sub, KUiSub, v.U(13));
        if (iSel[i]) aP.Icon(EIcCheck, v.W() - v.U(24), y + rh / 2, v.U(14), KUiAcc);
        aP.Rect(tx, y + rh - 1, v.W(), y + rh, KUiLine);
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
    TInt i = y / RowH();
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
