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

Image565 BmpImage565(CFbsBitmap& aBmp)
    {
    Image565 im;
    TSize s = aBmp.SizeInPixels();
    im.w = s.iWidth;
    im.h = s.iHeight;
    if (aBmp.DisplayMode() != EColor64K) { im.px = NULL; im.stride = 0; return im; }
    im.px = (u16*)aBmp.DataAddress();
    im.stride = CFbsBitmap::ScanLineLength(s.iWidth, EColor64K) / 2;
    return im;
    }

CFbsBitmap* OrientedCopyL(CFbsBitmap& aSrc, TInt aOrient)
    {
    if (aOrient <= 1 || aOrient > 8) return NULL;
    if (aSrc.DisplayMode() == EColor64K)
        {
        // deep-zoom detail of a very big photo stays 16-bit
        TSize s = aSrc.SizeInPixels();
        TSize o = aOrient >= 5 ? TSize(s.iHeight, s.iWidth) : s;
        CFbsBitmap* out = NewBitmapL(o, EColor64K);
        TBool ok;
        {
        TBmpLock lock(aSrc);
        Image565 in = BmpImage565(aSrc);
        Image565 dst = BmpImage565(*out);
        ok = in.px && dst.px;
        if (ok) orient565(in, dst, aOrient);
        }
        if (!ok) { delete out; User::Leave(KErrNotSupported); }
        return out;
        }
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

TBool ScaleInto(CFbsBitmap& aSrc, const TRect& r, CFbsBitmap& aDst)
    {
    TBmpLock lock(aSrc);
    Image out = BmpImage(aDst);
    if (!out.px) return EFalse;
    Image in = BmpImage(aSrc);
    if (in.px) { scaleBilinear(in, r.iTl.iX, r.iTl.iY, r.Width(), r.Height(), out); return ETrue; }
    Image565 in16 = BmpImage565(aSrc);
    if (in16.px) { scaleBilinear565(in16, r.iTl.iX, r.iTl.iY, r.Width(), r.Height(), out); return ETrue; }
    return EFalse;
    }

CFbsBitmap* ScaledCopyL(CFbsBitmap& aSrc, const TRect& aSrcRect, const TSize& aSize)
    {
    CFbsBitmap* out = NewBitmapL(aSize);
    TBool ok = ScaleInto(aSrc, aSrcRect, *out);
    // never hand back a blank (white) bitmap: callers fall back to the gc scaler
    if (!ok) { delete out; User::Leave(KErrNotSupported); }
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
