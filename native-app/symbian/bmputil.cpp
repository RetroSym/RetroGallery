// bmputil: see bmputil.h
#include "bmputil.h"
#include "../core/thumbcache.h"

using namespace gl;

CFbsBitmap* NewBitmapL(const TSize& aSize, TDisplayMode aMode)
    {
    CFbsBitmap* b = new (ELeave) CFbsBitmap;
    CleanupStack::PushL(b);
    User::LeaveIfError(b->Create(TSize(Max(1, aSize.iWidth), Max(1, aSize.iHeight)), aMode));
    CleanupStack::Pop(b);
    return b;
    }

Image BmpImage(CFbsBitmap& aBmp)
    {
    Image im;
    TSize s = aBmp.SizeInPixels();
    im.w = s.iWidth;
    im.h = s.iHeight;
    if (aBmp.DisplayMode() != EColor16MU && aBmp.DisplayMode() != EColor16MA)
        {
        im.px = NULL;
        im.stride = 0;
        return im;
        }
    im.px = (u32*)aBmp.DataAddress();
    im.stride = CFbsBitmap::ScanLineLength(s.iWidth, aBmp.DisplayMode()) / 4;
    return im;
    }

CFbsBitmap* OrientedCopyL(CFbsBitmap& aSrc, TInt aOrient)
    {
    if (aOrient <= 1 || aOrient > 8) return NULL;
    int deg = 0;
    bool mirror = false;
    orientationOps(aOrient, deg, mirror);
    TSize s = aSrc.SizeInPixels();
    TSize o = (deg == 90 || deg == 270) ? TSize(s.iHeight, s.iWidth) : s;
    CFbsBitmap* out = NewBitmapL(o);
    TBool ok = ETrue;
    {
    TBmpLock lock(aSrc);
    Image in = BmpImage(aSrc);
    Image dst = BmpImage(*out);
    if (!in.px || !dst.px) ok = EFalse;
    else if (mirror && deg == 0)
        {
        for (int y = 0; y < in.h; y++) Mem::Copy(dst.px + y * dst.stride, in.px + y * in.stride, in.w * 4);
        flipH(dst);
        }
    else if (mirror)
        {
        flipH(in);                       // mirrored, turned, then aSrc put back as it was
        rotate(in, dst, deg);
        flipH(in);
        }
    else rotate(in, dst, deg);
    }
    if (!ok) { delete out; return NULL; }   // never delete with the heap locked
    return out;
    }

void ScaleInto(CFbsBitmap& aSrc, const TRect& r, CFbsBitmap& aDst)
    {
    TBmpLock lock(aSrc);
    Image in = BmpImage(aSrc);
    Image out = BmpImage(aDst);
    if (!in.px || !out.px) return;
    scaleBilinear(in, r.iTl.iX, r.iTl.iY, r.Width(), r.Height(), out);
    }

CFbsBitmap* ScaledCopyL(CFbsBitmap& aSrc, const TRect& aSrcRect, const TSize& aSize)
    {
    CFbsBitmap* out = NewBitmapL(aSize);
    ScaleInto(aSrc, aSrcRect, *out);
    return out;
    }

CFbsBitmap* ThumbBitmapL(const u16* a565, TInt aSide)
    {
    CFbsBitmap* out = NewBitmapL(TSize(aSide, aSide));
    TBmpLock lock(*out);
    Image dst = BmpImage(*out);
    if (!dst.px) return out;
    if (aSide == kThumbSide)
        {
        for (int y = 0; y < kThumbSide; y++)
            for (int x = 0; x < kThumbSide; x++)
                dst.px[y * dst.stride + x] = from565(a565[y * kThumbSide + x]);
        return out;
        }
    // through a small 96x96 buffer on the stack-free heap
    u32* tmp = (u32*)User::Alloc(kThumbSide * kThumbSide * 4);
    if (!tmp) return out;
    for (int i = 0; i < kThumbSide * kThumbSide; i++) tmp[i] = from565(a565[i]);
    Image in;
    in.px = tmp; in.w = in.h = in.stride = kThumbSide;
    scaleBilinear(in, 0, 0, kThumbSide, kThumbSide, dst);
    User::Free(tmp);
    return out;
    }

void MakeThumb(CFbsBitmap& aSrc, u16* aOut)
    {
    TBmpLock lock(aSrc);
    Image in = BmpImage(aSrc);
    if (!in.px) { Mem::FillZ(aOut, kThumbBytes); return; }
    makeThumb(in.px, in.w, in.h, in.stride, aOut);
    }

void FillBitmap(CFbsBitmap& aBmp, TUint32 aRgb)
    {
    TBmpLock lock(aBmp);
    Image im = BmpImage(aBmp);
    if (!im.px) return;
    for (int y = 0; y < im.h; y++)
        {
        u32* r = im.px + y * im.stride;
        for (int x = 0; x < im.w; x++) r[x] = aRgb;
        }
    }
