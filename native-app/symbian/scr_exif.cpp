// scr_exif: every EXIF tag in one photo, grouped (Camera, Exposure, GPS, ...).
// Reads only the start of the file: the EXIF block sits in the first 64 KB, rarely more.
#include "screens.h"
#include "ui_log.h"
#include "../core/exiftags.h"
#include "../core/media.h"

using namespace gl;

class CExifScreen : public CGalScreen
    {
public:
    CExifScreen(CGalView& aView) : CGalScreen(aView) {}
    void ConstructL(TInt aItem);
    void Draw(TUiPainter& aP);
    TBool Animate(TInt64 aNow) { return iScroll.Step(aNow); }
    void Touch(TInt aFinger, TInt aType, const TPoint& aPt, TInt64 aT);
    TBool Busy() const { return iDown || iScroll.Moving(); }
private:
    TInt Top() const { return iView.U(52); }
    TInt RowH() const { return iView.U(44); }
    TInt HeadH() const { return iView.U(36); }
    TInt RowHeight(TInt i) const;
    void Measure();
    Vec<ExifTag> iTags;
    TBuf<128> iName;
    TScroller iScroll;
    TBool iDown, iMoved;
    TPoint iDownPt;
    TInt iTotal;
    TBool iNoExif;
    };

CGalScreen* NewExifScreenL(CGalView& aView, TInt aItem)
    {
    CExifScreen* s = new (ELeave) CExifScreen(aView);
    CleanupStack::PushL(s);
    s->ConstructL(aItem);
    CleanupStack::Pop(s);
    return s;
    }

void CExifScreen::ConstructL(TInt aItem)
    {
    CGallery& g = iView.Gal();
    TFileName path;
    g.PathOf(aItem, path);
    TParsePtrC pp(path);
    iName.Copy(pp.NameAndExt().Left(128));
    RFile f;
    User::LeaveIfError(f.Open(g.Fs(), path, EFileRead | EFileShareReadersOnly));
    CleanupClosePushL(f);
    TInt size = 0;
    f.Size(size);
    TInt want = Min(size, 64 * 1024);
    HBufC8* buf = HBufC8::NewLC(want);
    TPtr8 p = buf->Des();
    User::LeaveIfError(f.Read(p, want));
    u32 off = 0, len = 0, need = 0;
    TBool found = findExifBlock(p.Ptr(), p.Length(), off, len, &need);
    if (!found && need > (u32)p.Length() && need <= 256 * 1024 && (TInt)need <= size)
        {
        // a big maker note or preview pushed the block further in
        CleanupStack::PopAndDestroy(buf);
        buf = HBufC8::NewLC(need);
        TPtr8 p2 = buf->Des();
        User::LeaveIfError(f.Read(0, p2, need));
        p.Set(p2);
        found = findExifBlock(p.Ptr(), p.Length(), off, len, &need);
        }
    if (found) listExifTags(p.Ptr() + off, len, iTags);
    iNoExif = iTags.size() == 0;
    CleanupStack::PopAndDestroy(2);   // buf, f
    Measure();
    }

TInt CExifScreen::RowHeight(TInt i) const
    {
    TInt h = RowH();
    // a new group gets its heading
    if (i == 0 || iTags[i].ifd != iTags[i - 1].ifd) h += HeadH();
    return h;
    }

void CExifScreen::Measure()
    {
    iTotal = iView.U(40);
    for (TInt i = 0; i < iTags.size(); i++) iTotal += RowHeight(i);
    iTotal += iView.U(24);
    iScroll.SetMax(Max(0, iTotal - (iView.H() - Top())));
    }

void CExifScreen::Draw(TUiPainter& aP)
    {
    CGalView& v = iView;
    aP.Rect(0, 0, v.W(), v.H(), KUiBg);
    TInt y = Top() - iScroll.Pos();
    aP.TextFit(v.U(16), y + v.U(12), iName, KUiSub, v.U(13), v.W() - v.U(32));
    y += v.U(40);
    if (iNoExif)
        aP.TextCentre(v.W() / 2, Top() + v.U(120), _L("This picture has no EXIF information"), KUiSub, v.U(15));
    TBuf<112> t;
    for (TInt i = 0; i < iTags.size(); i++)
        {
        TInt h = RowHeight(i);
        if (y + h < Top()) { y += h; continue; }
        if (y > v.H()) break;
        const ExifTag& e = iTags[i];
        TBool head = i == 0 || e.ifd != iTags[i - 1].ifd;
        if (head)
            {
            t.Copy(TPtrC8((const TUint8*)exifIfdTitle(e.ifd)).Left(40));
            t.UpperCase();
            aP.Text(v.U(16), y + v.U(14), t, KUiDim, v.U(12), ETrue);
            y += HeadH();
            }
        TBool last = i + 1 == iTags.size() || iTags[i + 1].ifd != e.ifd;
        TBool first = head;
        // rows sit on a rounded card per group
        TInt r = v.U(10);
        if (first && last) aP.RRect(v.U(12), y, v.W() - v.U(12), y + RowH(), r, KUiCard);
        else if (first) { aP.RRect(v.U(12), y, v.W() - v.U(12), y + RowH() + r, r, KUiCard); }
        else if (last) { aP.Rect(v.U(12), y, v.W() - v.U(12), y + r, KUiCard); aP.RRect(v.U(12), y, v.W() - v.U(12), y + RowH(), r, KUiCard); }
        else aP.Rect(v.U(12), y, v.W() - v.U(12), y + RowH(), KUiCard);
        if (!first) aP.Rect(v.U(24), y, v.W() - v.U(12), y + 1, KUiLine);
        t.Copy(TPtrC8((const TUint8*)e.name).Left(36));
        TInt nameW = v.W() * 45 / 100 - v.U(24);
        aP.TextFit(v.U(24), y + (RowH() - v.U(14)) / 2, t, KUiSub, v.U(13), nameW);
        t.Copy(TPtrC8((const TUint8*)e.value).Left(112));
        TInt vx = v.W() * 45 / 100;
        aP.TextFit(vx, y + (RowH() - v.U(15)) / 2, t, KUiFg, v.U(14), v.W() - v.U(24) - vx);
        y += RowH();
        }
    // top bar over the list
    TBuf<4> none;
    v.TopBar(aP, _L("EXIF"), ETrue, none);
    }

void CExifScreen::Touch(TInt aFinger, TInt aType, const TPoint& aPt, TInt64 aT)
    {
    if (aFinger) return;
    CGalView& v = iView;
    switch (aType)
        {
    case ETouchDown:
        iDown = ETrue;
        iMoved = EFalse;
        iDownPt = aPt;
        iScroll.Down(aT, aPt.iY);
        break;
    case ETouchMove:
        if (!iMoved && Abs(aPt.iY - iDownPt.iY) > v.U(8)) iMoved = ETrue;
        if (iMoved) iScroll.Drag(aT, aPt.iY);
        break;
    case ETouchUp:
        iDown = EFalse;
        if (iMoved) { iScroll.Up(aT, aPt.iY); break; }
        {
        TInt which = -1;
        if (v.TopBarHit(aPt, which) && which == 0) { v.Pop(); return; }
        }
        break;
        }
    v.Redraw();
    }
