// ui_gfx: see ui_gfx.h
#include <coemain.h>
#include <w32std.h>
#include <utf.h>
#include "ui_gfx.h"
#include "bmputil.h"
#include "../core/aa.h"

using gl::AaPath;
static inline TInt Fx(TInt aPx) { return aPx * gl::kAaOne; }            // pixel edge
static inline TInt Fc(TInt aPx) { return aPx * gl::kAaOne + gl::kAaOne / 2; }   // pixel centre

TUint32 UiBlend(TUint32 c1, TUint32 c2, TInt a)
    {
    TUint32 out = 0;
    for (TInt sh = 16; sh >= 0; sh -= 8)
        {
        TInt x = (c1 >> sh) & 255;
        TInt y = (c2 >> sh) & 255;
        TInt v = x + ((y - x) * a + (y >= x ? 500 : -500)) / 1000;
        if (v < 0) v = 0;
        if (v > 255) v = 255;
        out |= ((TUint32)v) << sh;
        }
    return out;
    }

TUint32 UiScale(TUint32 c, TInt f)
    {
    TUint32 out = 0;
    for (TInt sh = 16; sh >= 0; sh -= 8)
        {
        TInt v = (TInt)((c >> sh) & 255) * f / 1000;
        if (v > 255) v = 255;
        out |= ((TUint32)v) << sh;
        }
    return out;
    }

// ------------------------------------------------------------------ fonts
CUiFonts* CUiFonts::NewL(CFbsBitmapDevice* aDevice)
    {
    CUiFonts* self = new (ELeave) CUiFonts;
    self->iDev = aDevice;
    self->iBase = CCoeEnv::Static()->NormalFont()->FontSpecInTwips();
    self->iBase.iFontStyle.SetBitmapType(EAntiAliasedGlyphBitmap);
    return self;
    }

CUiFonts::~CUiFonts()
    {
    for (TInt i = 0; i < iCount; i++)
        iDev->ReleaseFont(iFont[i]);
    }

CFont* CUiFonts::Font(TInt aPx, TBool aBold)
    {
    aBold = aBold ? 1 : 0;
    for (TInt i = 0; i < iCount; i++)
        if (iPx[i] == aPx && iBold[i] == aBold)
            return iFont[i];
    TFontSpec spec = iBase;
    spec.iHeight = aPx;
    spec.iFontStyle.SetStrokeWeight(aBold ? EStrokeWeightBold : EStrokeWeightNormal);
    CFont* f = NULL;
    if (iDev->GetNearestFontToDesignHeightInPixels(f, spec) != KErrNone || !f)
        return const_cast<CFont*>(CCoeEnv::Static()->NormalFont());   // never released (not in the table)
    if (iCount == KMax)
        {
        // table full: drop the oldest
        iDev->ReleaseFont(iFont[0]);
        for (TInt k = 1; k < KMax; k++)
            { iPx[k - 1] = iPx[k]; iBold[k - 1] = iBold[k]; iFont[k - 1] = iFont[k]; }
        iCount--;
        }
    iPx[iCount] = aPx;
    iBold[iCount] = aBold;
    iFont[iCount] = f;
    iCount++;
    return f;
    }

// ------------------------------------------------------------------ painter
TUiPainter::TUiPainter(CFbsBitGc& aGc, CUiFonts& aFonts, TInt aW)
    : iGc(aGc), iFonts(aFonts), iW(aW), iTarget(NULL), iClipOn(EFalse)
    {
    }

void TUiPainter::SetOrigin(const TPoint& aOrigin)
    {
    iOrigin = aOrigin;
    iGc.SetOrigin(aOrigin);
    }

void TUiPainter::SetClip(const TRect& aRect)
    {
    iGc.SetClippingRect(aRect);          // CFbsBitGc moves it by the origin
    iClip = aRect;
    iClip.Move(iOrigin);
    iClipOn = ETrue;
    }

void TUiPainter::NoClip()
    {
    iGc.CancelClippingRect();
    iClipOn = EFalse;
    }

TBool TUiPainter::Fill(AaPath& aPath, TUint32 aCol)
    {
    if (!iTarget || !aPath.ok()) return EFalse;
    if (!aPath.edges()) return ETrue;
    TBmpLock lock(*iTarget);
    gl::Image im = BmpImage(*iTarget);
    if (!im.px) return EFalse;
    gl::AaClip c;
    if (iClipOn) { c.x1 = iClip.iTl.iX; c.y1 = iClip.iTl.iY; c.x2 = iClip.iBr.iX; c.y2 = iClip.iBr.iY; }
    else { c.x1 = 0; c.y1 = 0; c.x2 = im.w; c.y2 = im.h; }
    gl::aaFill(aPath, im, aCol, 255, c, iOrigin.iX, iOrigin.iY);
    return ETrue;
    }

TBool TUiPainter::PolyF(const TInt* aXy, TInt aN, TUint32 aCol)
    {
    if (!iTarget || aN < 3) return !!iTarget;
    AaPath path;
    path.moveTo(aXy[0], aXy[1]);
    for (TInt i = 1; i < aN; i++) path.lineTo(aXy[2 * i], aXy[2 * i + 1]);
    path.close(0);
    return Fill(path, aCol);
    }

TBool TUiPainter::LinesF(const TInt* aXy, TInt aN, TUint32 aCol, TInt aW256)
    {
    if (!iTarget) return EFalse;
    AaPath path;
    path.addStroke(aXy, aN, aW256);
    return Fill(path, aCol);
    }

void TUiPainter::Rect(TInt x1, TInt y1, TInt x2, TInt y2, TUint32 aCol)
    {
    if (x2 <= x1 || y2 <= y1) return;
    iGc.SetPenStyle(CGraphicsContext::ENullPen);
    iGc.SetBrushStyle(CGraphicsContext::ESolidBrush);
    iGc.SetBrushColor(UiRgb(aCol));
    iGc.DrawRect(TRect(x1, y1, x2, y2));
    }

void TUiPainter::RRect(TInt x1, TInt y1, TInt x2, TInt y2, TInt r, TUint32 aCol)
    {
    TInt m = Min((x2 - x1) / 2, (y2 - y1) / 2);
    if (r > m) r = m;
    if (r < 2) { Rect(x1, y1, x2, y2, aCol); return; }
    if (iTarget)
        {
        // straight parts with the gc, the four round corners smooth
        Rect(x1 + r, y1, x2 - r, y2, aCol);
        Rect(x1, y1 + r, x1 + r, y2 - r, aCol);
        Rect(x2 - r, y1 + r, x2, y2 - r, aCol);
        AaPath path;
        TInt R = Fx(r);
        TInt cx[4] = { Fx(x1 + r), Fx(x2 - r), Fx(x2 - r), Fx(x1 + r) };
        TInt cy[4] = { Fx(y1 + r), Fx(y1 + r), Fx(y2 - r), Fx(y2 - r) };
        for (TInt k = 0; k < 4; k++)
            {
            // quarter disc: centre, then round from one side to the next
            TInt q = (k + 2) & 3;          // top-left starts at the left (quarter 2)
            path.moveTo(cx[k], cy[k]);
            TInt step = r < 3 ? 16 : (r < 10 ? 8 : (r < 40 ? 4 : 2));
            for (TInt a = q * 64; a <= q * 64 + 64; a += step)
                path.lineTo(cx[k] + (TInt)(((TInt64)R * gl::aaCos(a) + 32768) >> 16),
                            cy[k] + (TInt)(((TInt64)R * gl::aaSin(a) + 32768) >> 16));
            path.close(1);
            }
        if (Fill(path, aCol)) return;
        }
    iGc.SetPenStyle(CGraphicsContext::ESolidPen);
    iGc.SetPenSize(TSize(1, 1));
    iGc.SetPenColor(UiRgb(aCol));
    iGc.SetBrushStyle(CGraphicsContext::ESolidBrush);
    iGc.SetBrushColor(UiRgb(aCol));
    iGc.DrawRoundRect(TRect(x1, y1, x2, y2), TSize(r, r));
    }

void TUiPainter::Frame(TInt x1, TInt y1, TInt x2, TInt y2, TUint32 aCol)
    {
    iGc.SetPenStyle(CGraphicsContext::ESolidPen);
    iGc.SetPenSize(TSize(1, 1));
    iGc.SetPenColor(UiRgb(aCol));
    iGc.SetBrushStyle(CGraphicsContext::ENullBrush);
    iGc.DrawRect(TRect(x1, y1, x2, y2));
    }

void TUiPainter::Circle(TInt cx, TInt cy, TInt r, TUint32 aCol)
    {
    if (r < 1) r = 1;
    if (iTarget)
        {
        // same box as the gc's ellipse: 2r+1 pixels across
        AaPath path;
        path.addCircle(Fc(cx), Fc(cy), Fx(r) + gl::kAaOne / 2);
        if (Fill(path, aCol)) return;
        }
    iGc.SetPenStyle(CGraphicsContext::ESolidPen);
    iGc.SetPenSize(TSize(1, 1));
    iGc.SetPenColor(UiRgb(aCol));
    iGc.SetBrushStyle(CGraphicsContext::ESolidBrush);
    iGc.SetBrushColor(UiRgb(aCol));
    iGc.DrawEllipse(TRect(cx - r, cy - r, cx + r + 1, cy + r + 1));
    }

void TUiPainter::Ring(TInt cx, TInt cy, TInt r, TUint32 aCol, TInt aW)
    {
    if (aW < 1) aW = 1;
    if (iTarget)
        {
        // the gc's pen sits across the circle's edge: half in, half out
        AaPath path;
        path.addRing(Fc(cx), Fc(cy), Fx(r) + gl::kAaOne / 2 + Fx(aW) / 2, Fx(aW));
        if (Fill(path, aCol)) return;
        }
    iGc.SetPenStyle(CGraphicsContext::ESolidPen);
    iGc.SetPenSize(TSize(aW, aW));
    iGc.SetPenColor(UiRgb(aCol));
    iGc.SetBrushStyle(CGraphicsContext::ENullBrush);
    iGc.DrawEllipse(TRect(cx - r, cy - r, cx + r + 1, cy + r + 1));
    iGc.SetPenSize(TSize(1, 1));
    }

void TUiPainter::Poly(const TPoint* aPts, TInt aN, TUint32 aCol)
    {
    if (iTarget && aN <= 16)
        {
        TInt xy[32];
        for (TInt i = 0; i < aN; i++) { xy[2 * i] = Fc(aPts[i].iX); xy[2 * i + 1] = Fc(aPts[i].iY); }
        if (PolyF(xy, aN, aCol)) return;
        }
    iGc.SetPenStyle(CGraphicsContext::ESolidPen);
    iGc.SetPenSize(TSize(1, 1));
    iGc.SetPenColor(UiRgb(aCol));
    iGc.SetBrushStyle(CGraphicsContext::ESolidBrush);
    iGc.SetBrushColor(UiRgb(aCol));
    iGc.DrawPolygon(aPts, aN, CGraphicsContext::EWinding);
    }

void TUiPainter::Lines(const TPoint* aPts, TInt aN, TUint32 aCol, TInt aW)
    {
    if (iTarget && aN <= 16)
        {
        TInt xy[32];
        for (TInt i = 0; i < aN; i++) { xy[2 * i] = Fc(aPts[i].iX); xy[2 * i + 1] = Fc(aPts[i].iY); }
        if (LinesF(xy, aN, aCol, Fx(Max(1, aW)))) return;
        }
    iGc.SetPenStyle(CGraphicsContext::ESolidPen);
    iGc.SetPenSize(TSize(aW, aW));
    iGc.SetPenColor(UiRgb(aCol));
    iGc.SetBrushStyle(CGraphicsContext::ENullBrush);
    iGc.DrawPolyLine(aPts, aN);
    iGc.SetPenSize(TSize(1, 1));
    }

TInt TUiPainter::Width(const TDesC& aText, TInt aSize, TBool aBold)
    {
    return iFonts.Font(aSize, aBold)->TextWidthInPixels(aText);
    }

void TUiPainter::Text(TInt x, TInt y, const TDesC& aText, TUint32 aCol, TInt aSize, TBool aBold)
    {
    if (aText.Length() == 0) return;
    CFont* f = iFonts.Font(aSize, aBold);
    iGc.UseFont(f);
    iGc.SetPenStyle(CGraphicsContext::ESolidPen);
    iGc.SetPenColor(UiRgb(aCol));
    iGc.SetBrushStyle(CGraphicsContext::ENullBrush);
    // the python painter puts the baseline at y + 0.82*size
    iGc.DrawText(aText, TPoint(x, y + (aSize * 82) / 100));
    iGc.DiscardFont();
    }

void TUiPainter::Fit(const TDesC& aText, TInt aSize, TInt aMaxW, TBool aBold, TDes& aOut)
    {
    aOut.Zero();
    if (aMaxW <= 0) return;
    CFont* f = iFonts.Font(aSize, aBold);
    TPtrC t = aText.Left(aOut.MaxLength());
    if (f->TextWidthInPixels(t) <= aMaxW && t.Length() == aText.Length())
        { aOut.Copy(t); return; }
    _LIT(KDots, "..");
    TInt n = f->TextCount(t, aMaxW - f->TextWidthInPixels(KDots));
    if (n > aOut.MaxLength() - 2) n = aOut.MaxLength() - 2;
    if (n < 0) n = 0;
    aOut.Copy(t.Left(n));
    aOut.TrimRight();
    aOut.Append(KDots);
    }

void TUiPainter::TextFit(TInt x, TInt y, const TDesC& aText, TUint32 aCol, TInt aSize, TInt aMaxW, TBool aBold)
    {
    TBuf<160> b;
    Fit(aText, aSize, aMaxW, aBold, b);
    Text(x, y, b, aCol, aSize, aBold);
    }

void TUiPainter::TextCentre(TInt cx, TInt y, const TDesC& aText, TUint32 aCol, TInt aSize, TBool aBold)
    {
    Text(cx - Width(aText, aSize, aBold) / 2, y, aText, aCol, aSize, aBold);
    }

TInt TUiPainter::Wrap(const TDesC& aText, TInt x, TInt y, TInt aMaxW, TInt aSize, TUint32 aCol,
                      TInt aMaxLines, TBool aBold, TInt aStep, TBool aDraw)
    {
    CFont* f = iFonts.Font(aSize, aBold);
    if (aStep <= 0) aStep = aSize * 135 / 100;
    TInt n = 0;
    TInt pos = 0;
    TInt len = aText.Length();
    while (pos < len && n < aMaxLines)
        {
        while (pos < len && aText[pos] == ' ') pos++;
        if (pos >= len) break;
        TPtrC rest = aText.Mid(pos);
        TInt fit = f->TextCount(rest, aMaxW);
        if (fit <= 0) fit = 1;
        TInt take = fit;
        if (fit < rest.Length())
            {
            // break at the last space that fits
            TInt sp = fit;
            while (sp > 0 && rest[sp] != ' ') sp--;
            if (sp > 0) take = sp;
            }
        TPtrC line = rest.Left(take);
        if (aDraw)
            {
            if (n == aMaxLines - 1 && pos + take < len)
                TextFit(x, y, rest, aCol, aSize, aMaxW, aBold);
            else
                Text(x, y, line, aCol, aSize, aBold);
            }
        pos += take;
        y += aStep;
        n++;
        }
    return n;
    }

// ------------------------------------------------------------------ icons
// Icon shapes in 1/1000 of the half size h, as in pys60/ui.py icon().
void TUiPainter::IconPoly(const TInt* aPm, TInt aN, TInt cx, TInt cy, TInt h, TUint32 aCol, TInt aDir)
    {
    if (iTarget && aN <= 12)
        {
        // sub-pixel corners: the shape keeps its true proportions at small sizes
        TInt xy[24];
        for (TInt i = 0; i < aN; i++)
            {
            xy[2 * i] = Fc(cx) + aPm[2 * i] * h * gl::kAaOne / 1000;
            xy[2 * i + 1] = Fc(cy) + aDir * aPm[2 * i + 1] * h * gl::kAaOne / 1000;
            }
        if (PolyF(xy, aN, aCol)) return;
        }
    TPoint pts[12];
    for (TInt i = 0; i < aN && i < 12; i++)
        pts[i] = TPoint(cx + aPm[2 * i] * h / 1000, cy + aDir * aPm[2 * i + 1] * h / 1000);
    Poly(pts, aN, aCol);
    }

void TUiPainter::IconLines(const TInt* aPm, TInt aN, TInt cx, TInt cy, TInt h, TUint32 aCol, TInt aW, TInt aDir)
    {
    if (iTarget && aN <= 12)
        {
        TInt xy[24];
        for (TInt i = 0; i < aN; i++)
            {
            xy[2 * i] = Fc(cx) + aPm[2 * i] * h * gl::kAaOne / 1000;
            xy[2 * i + 1] = Fc(cy) + aDir * aPm[2 * i + 1] * h * gl::kAaOne / 1000;
            }
        if (LinesF(xy, aN, aCol, Fx(Max(1, aW)))) return;
        }
    TPoint pts[12];
    for (TInt i = 0; i < aN && i < 12; i++)
        pts[i] = TPoint(cx + aPm[2 * i] * h / 1000, cy + aDir * aPm[2 * i + 1] * h / 1000);
    Lines(pts, aN, aCol, aW);
    }

void TUiPainter::IconRect(TInt x1, TInt y1, TInt x2, TInt y2, TInt cx, TInt cy, TInt h, TUint32 aCol)
    {
    Rect(cx + x1 * h / 1000, cy + y1 * h / 1000, cx + x2 * h / 1000, cy + y2 * h / 1000, aCol);
    }

void TUiPainter::Icon(TInt aIcon, TInt cx, TInt cy, TInt s, TUint32 aCol)
    {
    TInt h = s / 2;
    if (h < 1) h = 1;
    TInt w9 = Max(2, s / 9), w10 = Max(2, s / 10), w11 = Max(2, s / 11), w12 = Max(2, s / 12);
    switch (aIcon)
        {
    case EIcPlay:
        { static const TInt p[] = {-600, -800, 850, 0, -600, 800}; IconPoly(p, 3, cx, cy, h, aCol, 1); break; }
    case EIcPause:
        {
        TInt bw = s * 22 / 100;
        Rect(cx - h * 65 / 100, cy - h * 8 / 10, cx - h * 65 / 100 + bw, cy + h * 8 / 10, aCol);
        Rect(cx + h * 65 / 100 - bw, cy - h * 8 / 10, cx + h * 65 / 100, cy + h * 8 / 10, aCol);
        break;
        }
    case EIcNext:
    case EIcPrev:
        {
        TInt d = aIcon == EIcNext ? 1 : -1;
        TPoint t[3] = { TPoint(cx - d * h * 75 / 100, cy - h * 7 / 10), TPoint(cx + d * h * 4 / 10, cy),
                        TPoint(cx - d * h * 75 / 100, cy + h * 7 / 10) };
        Poly(t, 3, aCol);
        TInt bx = cx + d * h * 45 / 100;
        TInt bx2 = bx + d * s * 16 / 100;
        Rect(Min(bx, bx2), cy - h * 7 / 10, Max(bx, bx2), cy + h * 7 / 10, aCol);
        break;
        }
    case EIcSearch:
        {
        TInt r = s * 3 / 10;
        Ring(cx - s * 8 / 100, cy - s * 8 / 100, r, aCol, w10);
        TPoint l[2] = { TPoint(cx + r * 55 / 100, cy + r * 55 / 100), TPoint(cx + h * 9 / 10, cy + h * 9 / 10) };
        Lines(l, 2, aCol, Max(2, s / 8));
        break;
        }
    case EIcBack:
        {
        static const TInt a[] = {700, 0, -700, 0};
        static const TInt b[] = {-50, -650, -700, 0, -50, 650};
        IconLines(a, 2, cx, cy, h, aCol, w9, 1);
        IconLines(b, 3, cx, cy, h, aCol, w9, 1);
        break;
        }
    case EIcDown:
        { static const TInt a[] = {-700, -300, 0, 350, 700, -300}; IconLines(a, 3, cx, cy, h, aCol, w9, 1); break; }
    case EIcGear:
        Ring(cx, cy, h * 62 / 100, aCol, Max(2, s / 8));
        Circle(cx, cy, h * 2 / 10, aCol);
        Circle(cx, cy - h * 82 / 100, Max(1, h * 16 / 100), aCol);
        Circle(cx, cy + h * 82 / 100, Max(1, h * 16 / 100), aCol);
        Circle(cx - h * 82 / 100, cy, Max(1, h * 16 / 100), aCol);
        Circle(cx + h * 82 / 100, cy, Max(1, h * 16 / 100), aCol);
        break;
    case EIcPerson:
        Circle(cx, cy - h * 35 / 100, h * 38 / 100, aCol);
        RRect(cx - h * 75 / 100, cy + h * 15 / 100, cx + h * 75 / 100, cy + h * 9 / 10, h * 35 / 100, aCol);
        break;
    case EIcMore:
        for (TInt k = -1; k <= 1; k++)
            Circle(cx, cy + k * s * 3 / 10, Max(2, s * 8 / 100), aCol);
        break;
    case EIcHomeO:
        {
        static const TInt a[] = {-800, -100, 0, -800, 800, -100, 800, 800, 250, 800, 250, 250,
                                 -250, 250, -250, 800, -800, 800, -800, -100};
        IconLines(a, 10, cx, cy, h, aCol, w11, 1);
        break;
        }
    case EIcExploreO:
        {
        Ring(cx, cy, h * 82 / 100, aCol, w11);
        static const TInt a[] = {320, -320, 120, 120, -320, 320, -120, -120, 320, -320};
        IconLines(a, 5, cx, cy, h, aCol, w11, 1);
        break;
        }
    case EIcLibraryO:
        {
        static const TInt a[] = {-700, -800, -700, 800};
        static const TInt b[] = {-200, -800, -200, 800};
        static const TInt c[] = {250, -800, 800, 800};
        IconLines(a, 2, cx, cy, h, aCol, w11, 1);
        IconLines(b, 2, cx, cy, h, aCol, w11, 1);
        IconLines(c, 2, cx, cy, h, aCol, w11, 1);
        break;
        }
    case EIcLibrary:
        {
        for (TInt k = 0; k < 3; k++)
            {
            TInt x = -750 + k * 420;
            IconRect(x, -800 + (k == 2 ? 150 : 0), x + 260, 800, cx, cy, h, aCol);
            }
        static const TInt p[] = {350, -650, 600, -720, 950, 720, 700, 800};
        IconPoly(p, 4, cx, cy, h, aCol, 1);
        break;
        }
    case EIcHeart:
    case EIcHeartOn:
        {
        TInt r = s * 24 / 100;
        if (aIcon == EIcHeartOn)
            {
            Circle(cx - r * 9 / 10, cy - r * 4 / 10, r, aCol);
            Circle(cx + r * 9 / 10, cy - r * 4 / 10, r, aCol);
            TPoint t[3] = { TPoint(cx - r * 185 / 100, cy - r * 15 / 100), TPoint(cx + r * 185 / 100, cy - r * 15 / 100),
                            TPoint(cx, cy + r * 2) };
            Poly(t, 3, aCol);
            }
        else
            {
            Ring(cx - r * 9 / 10, cy - r * 4 / 10, r, aCol, w12);
            Ring(cx + r * 9 / 10, cy - r * 4 / 10, r, aCol, w12);
            TPoint t[3] = { TPoint(cx - r * 18 / 10, cy), TPoint(cx, cy + r * 2), TPoint(cx + r * 18 / 10, cy) };
            Lines(t, 3, aCol, w12);
            }
        break;
        }
    case EIcQueue:
        {
        for (TInt k = 0; k < 3; k++)
            {
            TInt y = cy - h * 6 / 10 + k * h * 55 / 100;
            Rect(cx - h * 8 / 10, y, cx + h * 3 / 10, y + Max(2, s * 9 / 100), aCol);
            }
        static const TInt p[] = {450, 50, 950, 400, 450, 750};
        IconPoly(p, 3, cx, cy, h, aCol, 1);
        break;
        }
    case EIcShuffle:
        {
        static const TInt a[] = {-800, -500, -300, -500, 300, 500, 700, 500};
        static const TInt b[] = {-800, 500, -300, 500, 300, -500, 700, -500};
        static const TInt p1[] = {600, -800, 950, -500, 600, -200};
        static const TInt p2[] = {600, 200, 950, 500, 600, 800};
        IconLines(a, 4, cx, cy, h, aCol, w10, 1);
        IconLines(b, 4, cx, cy, h, aCol, w10, 1);
        IconPoly(p1, 3, cx, cy, h, aCol, 1);
        IconPoly(p2, 3, cx, cy, h, aCol, 1);
        break;
        }
    case EIcPlus:
    case EIcMinus:
        {
        TInt w = Max(2, s * 12 / 100);
        Rect(cx - h * 75 / 100, cy - w / 2, cx + h * 75 / 100, cy + w - w / 2, aCol);
        if (aIcon == EIcPlus)
            Rect(cx - w / 2, cy - h * 75 / 100, cx + w - w / 2, cy + h * 75 / 100, aCol);
        break;
        }
    case EIcRepeat:
    case EIcRepeat1:
        {
        static const TInt a[] = {-750, 100, -750, -450, 600, -450};
        static const TInt p1[] = {450, -750, 850, -450, 450, -150};
        static const TInt b[] = {750, -100, 750, 450, -600, 450};
        static const TInt p2[] = {-450, 150, -850, 450, -450, 750};
        IconLines(a, 3, cx, cy, h, aCol, w11, 1);
        IconPoly(p1, 3, cx, cy, h, aCol, 1);
        IconLines(b, 3, cx, cy, h, aCol, w11, 1);
        IconPoly(p2, 3, cx, cy, h, aCol, 1);
        if (aIcon == EIcRepeat1)
            IconRect(-60, -300, 100, 300, cx, cy, h, aCol);
        break;
        }
    case EIcThumbUp:
    case EIcThumbUpOn:
    case EIcThumbDown:
        {
        TInt d = aIcon == EIcThumbDown ? -1 : 1;
        static const TInt hand[] = {-450, -50, -100, -850, 50, -850, 120, -700, 0, -220,
                                    700, -220, 850, -50, 650, 750, 500, 850, -450, 850, -450, -50};
        static const TInt cuff[] = {-850, -50, -550, -50, -550, 850, -850, 850, -850, -50};
        if (aIcon == EIcThumbUpOn)
            {
            IconPoly(hand, 10, cx, cy, h, aCol, d);
            IconPoly(cuff, 4, cx, cy, h, aCol, d);
            }
        else
            {
            IconLines(hand, 11, cx, cy, h, aCol, w12, d);
            IconLines(cuff, 5, cx, cy, h, aCol, w12, d);
            }
        break;
        }
    case EIcClose:
        {
        static const TInt a[] = {-600, -600, 600, 600};
        static const TInt b[] = {600, -600, -600, 600};
        IconLines(a, 2, cx, cy, h, aCol, w9, 1);
        IconLines(b, 2, cx, cy, h, aCol, w9, 1);
        break;
        }
    case EIcLogo:
        Circle(cx, cy, h, KUiAcc);
        Circle(cx, cy, h * 3 / 10, KUiBg);
        break;
    case EIcVideo:
        {
        // a screen with a play mark
        static const TInt a[] = {-850, -600, 850, -600, 850, 600, -850, 600, -850, -600};
        IconLines(a, 5, cx, cy, h, aCol, w10, 1);
        static const TInt p[] = {-260, -330, 360, 0, -260, 330};
        IconPoly(p, 3, cx, cy, h, aCol, 1);
        break;
        }
    case EIcDl:
        {
        static const TInt a[] = {0, -800, 0, 360};
        static const TInt b[] = {-440, -40, 0, 400, 440, -40};
        static const TInt c[] = {-560, 680, 560, 680};
        IconLines(a, 2, cx, cy, h, aCol, Max(1, s / 9), 1);
        IconLines(b, 3, cx, cy, h, aCol, Max(1, s / 9), 1);
        IconLines(c, 2, cx, cy, h, aCol, Max(1, s / 9), 1);
        break;
        }
    case EIcPhotos:
        {
        // 2x2 rounded squares
        TInt g = Max(1, s / 12), q = (s - g) / 2;
        TInt x0 = cx - s / 2, y0 = cy - s / 2;
        RRect(x0, y0, x0 + q, y0 + q, s / 10, aCol);
        RRect(x0 + q + g, y0, x0 + s, y0 + q, s / 10, aCol);
        RRect(x0, y0 + q + g, x0 + q, y0 + s, s / 10, aCol);
        RRect(x0 + q + g, y0 + q + g, x0 + s, y0 + s, s / 10, aCol);
        break;
        }
    case EIcAlbums:
        {
        static const TInt a[] = {-850, -350, 600, -350, 600, 850, -850, 850, -850, -350};
        static const TInt b[] = {-550, -650, 850, -650, 850, 550};
        IconLines(a, 5, cx, cy, h, aCol, w11, 1);
        IconLines(b, 3, cx, cy, h, aCol, w11, 1);
        break;
        }
    case EIcShare:
        {
        static const TInt box[] = {-350, -200, -700, -200, -700, 850, 700, 850, 700, -200, 350, -200};
        static const TInt up[] = {0, 350, 0, -850};
        static const TInt head[] = {-350, -500, 0, -850, 350, -500};
        IconLines(box, 6, cx, cy, h, aCol, w11, 1);
        IconLines(up, 2, cx, cy, h, aCol, w11, 1);
        IconLines(head, 3, cx, cy, h, aCol, w11, 1);
        break;
        }
    case EIcTrash:
        {
        static const TInt lid[] = {-850, -550, 850, -550};
        static const TInt top[] = {-300, -550, -300, -850, 300, -850, 300, -550};
        static const TInt can[] = {-650, -550, -550, 850, 550, 850, 650, -550};
        static const TInt l1[] = {-200, -250, -170, 550};
        static const TInt l2[] = {200, -250, 170, 550};
        IconLines(lid, 2, cx, cy, h, aCol, w11, 1);
        IconLines(top, 4, cx, cy, h, aCol, w11, 1);
        IconLines(can, 4, cx, cy, h, aCol, w11, 1);
        IconLines(l1, 2, cx, cy, h, aCol, w12, 1);
        IconLines(l2, 2, cx, cy, h, aCol, w12, 1);
        break;
        }
    case EIcEdit:
        {
        // three sliders
        for (TInt k = -1; k <= 1; k++)
            {
            TInt y = cy + k * h * 6 / 10;
            Rect(cx - h * 85 / 100, y - Max(1, s / 22), cx + h * 85 / 100, y + Max(1, s / 22), aCol);
            Circle(cx + k * h * 4 / 10, y, Max(2, s * 11 / 100), aCol);
            }
        break;
        }
    case EIcInfo:
        Ring(cx, cy, h * 85 / 100, aCol, w12);
        Circle(cx, cy - h * 40 / 100, Max(1, s * 6 / 100), aCol);
        Rect(cx - Max(1, s / 20), cy - h * 12 / 100, cx + Max(1, s / 20) + 1, cy + h * 50 / 100, aCol);
        break;
    case EIcCheck:
        { static const TInt a[] = {-700, 0, -200, 550, 750, -550}; IconLines(a, 3, cx, cy, h, aCol, w9, 1); break; }
    case EIcUndo:
    case EIcRedo:
        {
        TInt d = aIcon == EIcUndo ? 1 : -1;
        static const TInt a[] = {-700, -250, 300, -250, 700, 100, 700, 450, 300, 800, -200, 800};
        static const TInt p[] = {-850, -250, -400, -650, -400, 150};
        TPoint pts[6];
        for (TInt i = 0; i < 6; i++) pts[i] = TPoint(cx + d * a[2 * i] * h / 1000, cy + a[2 * i + 1] * h / 1000);
        Lines(pts, 6, aCol, w11);
        TPoint t[3];
        for (TInt i = 0; i < 3; i++) t[i] = TPoint(cx + d * p[2 * i] * h / 1000, cy + p[2 * i + 1] * h / 1000);
        Poly(t, 3, aCol);
        break;
        }
    case EIcRotate:
        {
        static const TInt box[] = {-750, -150, 350, -150, 350, 850, -750, 850, -750, -150};
        static const TInt arc[] = {-300, -450, 150, -750, 500, -750, 800, -450, 800, -100};
        static const TInt p[] = {600, -150, 1000, -150, 800, 150};
        IconLines(box, 5, cx, cy, h, aCol, w11, 1);
        IconLines(arc, 5, cx, cy, h, aCol, w12, 1);
        IconPoly(p, 3, cx, cy, h, aCol, 1);
        break;
        }
    case EIcCrop:
        {
        static const TInt a[] = {-450, -900, -450, 450, 900, 450};
        static const TInt b[] = {-900, -450, 450, -450, 450, 900};
        IconLines(a, 3, cx, cy, h, aCol, w10, 1);
        IconLines(b, 3, cx, cy, h, aCol, w10, 1);
        break;
        }
    case EIcHidden:
        {
        static const TInt eye1[] = {-900, 0, -450, -450, 0, -550, 450, -450, 900, 0};
        static const TInt eye2[] = {-900, 0, -450, 450, 0, 550, 450, 450, 900, 0};
        static const TInt slash[] = {-750, -800, 750, 800};
        IconLines(eye1, 5, cx, cy, h, aCol, w12, 1);
        IconLines(eye2, 5, cx, cy, h, aCol, w12, 1);
        Circle(cx, cy, h * 22 / 100, aCol);
        IconLines(slash, 2, cx, cy, h, aCol, w11, 1);
        break;
        }
    case EIcClock:
        {
        Ring(cx, cy, h * 85 / 100, aCol, w12);
        static const TInt a[] = {0, -550, 0, 0, 400, 250};
        IconLines(a, 3, cx, cy, h, aCol, w11, 1);
        break;
        }
    case EIcCopy:
    case EIcPaste:
        {
        static const TInt back[] = {-350, -500, -350, -850, 750, -850, 750, 350, 400, 350};
        static const TInt front[] = {-750, -450, 350, -450, 350, 850, -750, 850, -750, -450};
        IconLines(back, 5, cx, cy, h, aCol, w12, 1);
        IconLines(front, 5, cx, cy, h, aCol, w12, 1);
        if (aIcon == EIcPaste)
            {
            static const TInt ar[] = {-200, 600, -200, 0};
            static const TInt hd[] = {-450, 200, -200, -50, 50, 200};
            IconLines(ar, 2, cx, cy, h, aCol, w12, 1);
            IconLines(hd, 3, cx, cy, h, aCol, w12, 1);
            }
        break;
        }
    case EIcSun:
        {
        Circle(cx, cy, h * 38 / 100, aCol);
        static const TInt ray[] = {0, -900, 0, -620, 640, -640, 440, -440, 900, 0, 620, 0, 640, 640, 440, 440,
                                   0, 900, 0, 620, -640, 640, -440, 440, -900, 0, -620, 0, -640, -640, -440, -440};
        for (TInt k = 0; k < 8; k++) IconLines(ray + 4 * k, 2, cx, cy, h, aCol, w12, 1);
        break;
        }
    case EIcCurves:
        {
        static const TInt box[] = {-850, -850, 850, -850, 850, 850, -850, 850, -850, -850};
        static const TInt c[] = {-850, 850, -350, 500, 0, 0, 350, -500, 850, -850};
        IconLines(box, 5, cx, cy, h, KUiDim, Max(1, s / 18), 1);
        IconLines(c, 5, cx, cy, h, aCol, w11, 1);
        break;
        }
    case EIcLooks:
        Ring(cx - h * 30 / 100, cy - h * 15 / 100, h * 50 / 100, aCol, w12);
        Ring(cx + h * 30 / 100, cy - h * 15 / 100, h * 50 / 100, aCol, w12);
        Ring(cx, cy + h * 35 / 100, h * 50 / 100, aCol, w12);
        break;
    case EIcRestore:
        {
        static const TInt arc[] = {-650, -300, -300, -750, 300, -750, 750, -300, 750, 300, 300, 750, -300, 750, -650, 350};
        static const TInt p[] = {-900, -650, -450, -100, -950, -50};
        IconLines(arc, 8, cx, cy, h, aCol, w11, 1);
        IconPoly(p, 3, cx, cy, h, aCol, 1);
        break;
        }
    case EIcSlideshow:
        {
        static const TInt a[] = {-850, -650, 850, -650, 850, 650, -850, 650, -850, -650};
        static const TInt p[] = {-250, -350, 400, 0, -250, 350};
        IconLines(a, 5, cx, cy, h, aCol, w12, 1);
        IconPoly(p, 3, cx, cy, h, aCol, 1);
        break;
        }
    case EIcFolder:
        {
        static const TInt a[] = {-900, -650, -300, -650, -150, -450, 900, -450, 900, 750, -900, 750, -900, -650};
        IconLines(a, 7, cx, cy, h, aCol, w11, 1);
        break;
        }
    case EIcCamera:
        {
        static const TInt a[] = {-900, -400, -400, -400, -250, -700, 250, -700, 400, -400, 900, -400, 900, 750,
                                 -900, 750, -900, -400};
        IconLines(a, 9, cx, cy, h, aCol, w12, 1);
        Ring(cx, cy + h * 15 / 100, h * 35 / 100, aCol, w12);
        break;
        }
    case EIcFlip:
        {
        static const TInt mid[] = {0, -900, 0, 900};
        static const TInt l[] = {-150, -600, -850, 600, -150, 600};
        static const TInt r[] = {150, -600, 850, 600, 150, 600, 150, -600};
        IconLines(mid, 2, cx, cy, h, KUiDim, Max(1, s / 18), 1);
        IconPoly(l, 3, cx, cy, h, aCol, 1);
        IconLines(r, 4, cx, cy, h, aCol, w12, 1);
        break;
        }
    case EIcExport:
        {
        static const TInt a[] = {0, -850, 0, 300};
        static const TInt b[] = {-400, -100, 0, 300, 400, -100};
        static const TInt c[] = {-800, 300, -800, 850, 800, 850, 800, 300};
        IconLines(a, 2, cx, cy, h, aCol, w11, 1);
        IconLines(b, 3, cx, cy, h, aCol, w11, 1);
        IconLines(c, 4, cx, cy, h, aCol, w11, 1);
        break;
        }
    default:
        break;
        }
    }

// ------------------------------------------------------------------ canvas
CUiCanvas* CUiCanvas::NewL(const TSize& aSize, TDisplayMode aMode, TBool aWs)
    {
    CUiCanvas* self = new (ELeave) CUiCanvas;
    CleanupStack::PushL(self);
    if (aWs) self->iBmp = new (ELeave) CWsBitmap(CCoeEnv::Static()->WsSession());
    else self->iBmp = new (ELeave) CFbsBitmap;
    User::LeaveIfError(self->iBmp->Create(aSize, aMode));
    self->iDev = CFbsBitmapDevice::NewL(self->iBmp);
    User::LeaveIfError(self->iDev->CreateContext(self->iGc));
    CleanupStack::Pop(self);
    return self;
    }

CUiCanvas::~CUiCanvas()
    {
    delete iGc;
    delete iDev;
    delete iBmp;
    }

// ------------------------------------------------------------------ text helpers
HBufC* UiFromUtf8L(const TDesC8& aUtf8)
    {
    HBufC* b = HBufC::NewL(aUtf8.Length() + 1);
    TPtr p = b->Des();
    if (CnvUtfConverter::ConvertToUnicodeFromUtf8(p, aUtf8) < 0)
        p.Copy(aUtf8);    // not UTF-8: take the bytes as Latin-1
    // drop control characters the fonts cannot draw (pys60 clean())
    TInt j = 0;
    for (TInt i = 0; i < p.Length(); i++)
        {
        TUint c = p[i];
        if (c < 32 || (c >= 0xD800 && c <= 0xDFFF)) continue;
        p[j++] = (TUint16)c;
        }
    p.SetLength(j);
    p.Trim();
    return b;
    }

HBufC* UiFromUtf8L(const char* aUtf8)
    {
    if (!aUtf8) return HBufC::NewL(0);
    return UiFromUtf8L(TPtrC8((const TUint8*)aUtf8, User::StringLength((const TUint8*)aUtf8)));
    }

void UiFmtTime(TInt aSecs, TDes& aOut)
    {
    if (aSecs < 0) aSecs = 0;
    _LIT(KFmt, "%d:%02d");
    aOut.Format(KFmt, aSecs / 60, aSecs % 60);
    }
