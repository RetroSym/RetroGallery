// thumbs: see thumbs.h
#include "thumbs.h"
#include "gallery.h"
#include "bmputil.h"
#include "ui_log.h"
#include "../core/exif.h"
#include "../core/mp4info.h"
#include "../core/trash.h"

using namespace gl;

_LIT(KThumbData, "thumbs.dat");
_LIT(KThumbIndex, "thumbs.idx");
const TInt KMaxSlots = 12000;          // 12000 x 18 KB = 221 MB at most on the memory card
const TInt KMemMax = 300;              // bitmaps kept in RAM (~9 MB at 88 px)
const TInt KQueueMax = 80;
const TInt KSizedMax = 40;             // covers and strip thumbs at their own sizes
const TInt KHeadBytes = 96 * 1024;     // first bytes of a JPEG: EXIF with its preview
const TInt KDecodeTimeoutUs = 15000000;

// ------------------------------------------------------------------ RFile store
class CRFileStore : public CBase, public Store
    {
public:
    ~CRFileStore() { iFile.Close(); }
    TInt Open(RFs& aFs, const TDesC& aPath)
        {
        TInt err = iFile.Open(aFs, aPath, EFileRead | EFileWrite);
        if (err == KErrNotFound) err = iFile.Create(aFs, aPath, EFileRead | EFileWrite);
        return err;
        }
    bool read(u64 off, void* buf, int len)
        {
        TPtr8 p((TUint8*)buf, 0, len);
        if (iFile.Read((TInt)off, p, len) != KErrNone) return false;
        return p.Length() == len;
        }
    bool write(u64 off, const void* buf, int len)
        {
        return iFile.Write((TInt)off, TPtrC8((const TUint8*)buf, len)) == KErrNone;
        }
    u64 size()
        {
        TInt s = 0;
        iFile.Size(s);
        return (u64)s;
        }
    RFile iFile;
    };

// a Reader over RFile for the MP4 parser
class TFileReader : public Reader
    {
public:
    TFileReader(RFile& aF) : iF(aF) {}
    int read(u64 off, u8* buf, int len)
        {
        TPtr8 p(buf, 0, len);
        if (iF.Read((TInt)off, p, len) != KErrNone) return -1;
        return p.Length();
        }
    u64 size() { TInt s = 0; iF.Size(s); return (u64)s; }
    RFile& iF;
    };

// ------------------------------------------------------------------ construct
CThumbs* CThumbs::NewL(CGallery& aGal, MThumbObserver& aObs)
    {
    CThumbs* self = new (ELeave) CThumbs(aGal, aObs);
    CleanupStack::PushL(self);
    self->ConstructL();
    CleanupStack::Pop(self);
    return self;
    }

CThumbs::CThumbs(CGallery& aGal, MThumbObserver& aObs)
    : CActive(EPriorityLow), iGal(aGal), iObs(aObs), iFs(aGal.Fs()), iSide(88), iDiskBudget(24)
    {
    CActiveScheduler::Add(this);
    }

void CThumbs::ConstructL()
    {
    i565 = (u16*)User::AllocL(kThumbBytes);
    iStore = new (ELeave) CRFileStore;
    TFileName p(iGal.DataDir());
    p.Append(KThumbData);
    TInt err = iStore->Open(iFs, p);
    if (err != KErrNone) UiLog(_L("thumbs: data file %d"), err);
    iCache.init(iStore, KMaxSlots);
    // index
    TFileName ip(iGal.DataDir());
    ip.Append(KThumbIndex);
    RFile f;
    if (f.Open(iFs, ip, EFileRead) == KErrNone)
        {
        TInt size = 0;
        f.Size(size);
        HBufC8* b = HBufC8::New(size);
        if (b)
            {
            TPtr8 bp = b->Des();
            if (f.Read(bp) == KErrNone && !iCache.loadIndex(bp.Ptr(), bp.Length()))
                UiLog(_L("thumbs: index unreadable, starting empty"));
            delete b;
            }
        f.Close();
        }
    UiLog(_L("thumbs: %d on disk"), iCache.count());
    }

CThumbs::~CThumbs()
    {
    Cancel();
    Cleanup();
    Flush();
    MemClear();
    iMem.Close();
    SizedClear();
    iSized.Close();
    iQueue.Close();
    iFailed.Close();
    delete iStore;
    User::Free(i565);
    }

void CThumbs::Flush()
    {
    if (!iCache.dirty()) return;
    TInt n = iCache.indexSize();
    HBufC8* b = HBufC8::New(n);
    if (!b) return;
    TPtr8 bp = b->Des();
    bp.SetLength(n);
    iCache.saveIndex((u8*)bp.Ptr());
    TFileName ip(iGal.DataDir());
    ip.Append(KThumbIndex);
    RFile f;
    if (f.Replace(iFs, ip, EFileWrite) == KErrNone)
        {
        if (f.Write(bp) == KErrNone) iCache.clearDirty();
        f.Close();
        }
    delete b;
    iSinceSave = 0;
    }

// ------------------------------------------------------------------ memory level
CFbsBitmap* CThumbs::MemFind(u64 aKey)
    {
    for (TInt i = iMem.Count() - 1; i >= 0; i--)
        if (iMem[i].iKey == aKey) { iMem[i].iUse = ++iClock; return iMem[i].iBmp; }
    return NULL;
    }

void CThumbs::MemPut(u64 aKey, CFbsBitmap* aBmp)
    {
    if (iMem.Count() >= KMemMax)
        {
        TInt old = 0;
        for (TInt i = 1; i < iMem.Count(); i++) if (iMem[i].iUse < iMem[old].iUse) old = i;
        delete iMem[old].iBmp;
        iMem.Remove(old);
        }
    TMem m;
    m.iKey = aKey;
    m.iBmp = aBmp;
    m.iUse = ++iClock;
    if (iMem.Append(m) != KErrNone) delete aBmp;
    }

void CThumbs::MemClear()
    {
    for (TInt i = 0; i < iMem.Count(); i++) delete iMem[i].iBmp;
    iMem.Reset();
    }

void CThumbs::SetCellSize(TInt aSide)
    {
    if (aSide == iSide || aSide < 8) return;
    iSide = aSide;
    MemClear();
    }

void CThumbs::SizedClear()
    {
    for (TInt i = 0; i < iSized.Count(); i++) delete iSized[i].iBmp;
    iSized.Reset();
    }

CFbsBitmap* CThumbs::GetSized(TInt aItem, TInt aSide, TBool aWant)
    {
    if (aSide == iSide) return Get(aItem, aWant);
    Library& lib = iGal.Lib();
    if (aItem < 0 || aItem >= lib.count() || aSide < 8 || aSide > 400) return NULL;
    u64 key = lib.key(aItem);
    for (TInt i = iSized.Count() - 1; i >= 0; i--)
        if (iSized[i].iKey == key && iSized[i].iSide == aSide) { iSized[i].iUse = ++iClock; return iSized[i].iBmp; }
    if (iDiskBudget > 0 && iCache.has(key))
        {
        iDiskBudget--;
        if (iCache.get(key, i565))
            {
            CFbsBitmap* nb = NULL;
            TRAPD(err, nb = ThumbBitmapL(i565, aSide));
            if (err == KErrNone)
                {
                if (iSized.Count() >= KSizedMax)
                    {
                    TInt old = 0;
                    for (TInt i = 1; i < iSized.Count(); i++) if (iSized[i].iUse < iSized[old].iUse) old = i;
                    delete iSized[old].iBmp;
                    iSized.Remove(old);
                    }
                TSized e;
                e.iKey = key;
                e.iSide = aSide;
                e.iBmp = nb;
                e.iUse = ++iClock;
                if (iSized.Append(e) != KErrNone) { delete nb; return NULL; }
                return nb;
                }
            }
        return NULL;
        }
    Get(aItem, aWant);       // not on disk yet: make it the usual way
    return NULL;
    }

void CThumbs::Forget(u64 aKey)
    {
    for (TInt i = iSized.Count() - 1; i >= 0; i--)
        if (iSized[i].iKey == aKey) { delete iSized[i].iBmp; iSized.Remove(i); }
    for (TInt i = 0; i < iMem.Count(); i++)
        if (iMem[i].iKey == aKey) { delete iMem[i].iBmp; iMem.Remove(i); break; }
    iCache.remove(aKey);
    }

TBool CThumbs::Failed(TInt aItem) const
    {
    Library& lib = iGal.Lib();
    if (aItem < 0 || aItem >= lib.count()) return ETrue;
    u64 k = lib.key(aItem);
    for (TInt i = 0; i < iFailed.Count(); i++) if (iFailed[i] == k) return ETrue;
    return EFalse;
    }

CFbsBitmap* CThumbs::Get(TInt aItem, TBool aWant)
    {
    Library& lib = iGal.Lib();
    if (aItem < 0 || aItem >= lib.count()) return NULL;
    u64 key = lib.key(aItem);
    CFbsBitmap* b = MemFind(key);
    if (b) return b;
    if (iDiskBudget > 0 && iCache.has(key))
        {
        iDiskBudget--;
        if (iCache.get(key, i565))
            {
            CFbsBitmap* nb = NULL;
            TRAPD(err, nb = ThumbBitmapL(i565, iSide));
            if (err == KErrNone)
                {
                MemPut(key, nb);
                return nb;
                }
            }
        }
    if (!aWant) return NULL;
    if (IsFailed(key)) return NULL;
    Enqueue(key, aItem);
    return NULL;
    }

TBool CThumbs::IsFailed(u64 aKey) const
    {
    for (TInt i = 0; i < iFailed.Count(); i++) if (iFailed[i] == aKey) return ETrue;
    return EFalse;
    }

void CThumbs::Enqueue(u64 aKey, TInt aItem)
    {
    if (iJob.iKey == aKey && iDec) return;          // being made
    // to the end of the queue (newest = next)
    for (TInt i = 0; i < iQueue.Count(); i++)
        if (iQueue[i].iKey == aKey) { iQueue.Remove(i); break; }
    if (iQueue.Count() >= KQueueMax) iQueue.Remove(0);
    TJob j;
    j.iKey = aKey;
    j.iItem = aItem;
    iQueue.Append(j);
    Kick();
    }

// ---- Recently Deleted entries (not in the library): trash index -> job item -2 - index
u64 CThumbs::TrashKey(TInt aEntry) const
    {
    const TrashEntry& e = iGal.Trash().at(aEntry);
    u64 h = fnv64(e.stored, User::StringLength((const TUint8*)e.stored), 0x7261736854ULL);
    return h ? h : 1;
    }

TBool CThumbs::TrashFailed(TInt aEntry) const
    {
    if (aEntry < 0 || aEntry >= iGal.Trash().count()) return ETrue;
    return IsFailed(TrashKey(aEntry));
    }

CFbsBitmap* CThumbs::GetTrash(TInt aEntry, TBool aWant)
    {
    if (aEntry < 0 || aEntry >= iGal.Trash().count()) return NULL;
    u64 key = TrashKey(aEntry);
    CFbsBitmap* b = MemFind(key);
    if (b) return b;
    if (iDiskBudget > 0 && iCache.has(key))
        {
        iDiskBudget--;
        if (iCache.get(key, i565))
            {
            CFbsBitmap* nb = NULL;
            TRAPD(err, nb = ThumbBitmapL(i565, iSide));
            if (err == KErrNone) { MemPut(key, nb); return nb; }
            }
        }
    if (!aWant || IsFailed(key)) return NULL;
    Enqueue(key, -2 - aEntry);
    return NULL;
    }

void CThumbs::LibraryChanged()
    {
    iQueue.Reset();          // indices are stale; the grid asks again on its next frame
    }

void CThumbs::Pause(TBool aPause)
    {
    iPaused = aPause;
    if (!aPause) Kick();
    }

// ------------------------------------------------------------------ the worker
void CThumbs::Kick()
    {
    if (IsActive() || iDec || iPaused || !iQueue.Count()) return;
    // run StartNextL from RunL (never inside a draw)
    TRequestStatus* s = &iStatus;
    iStatus = KRequestPending;
    SetActive();
    User::RequestComplete(s, KErrNone);
    }

void CThumbs::Cleanup()
    {
    delete iDec;
    iDec = NULL;
    delete iData;
    iData = NULL;
    delete iBmp;
    iBmp = NULL;
    }

void CThumbs::Fail()
    {
    iFailed.Append(iJob.iKey);
    Cleanup();
    iObs.ThumbReady(iJob.iKey);      // draws the placeholder
    iJob.iKey = 0;
    }

void CThumbs::StartNextL()
    {
    Library& lib = iGal.Lib();
    while (iQueue.Count())
        {
        iJob = iQueue[iQueue.Count() - 1];
        iQueue.Remove(iQueue.Count() - 1);
        if (iCache.has(iJob.iKey)) { iJob.iKey = 0; continue; }
        if (iJob.iItem <= -2)
            {
            TInt en = -2 - iJob.iItem;
            if (en < iGal.Trash().count() && TrashKey(en) == iJob.iKey) break;
            }
        else if (iJob.iItem < lib.count() && lib.key(iJob.iItem) == iJob.iKey) break;
        iJob.iKey = 0;
        }
    if (!iJob.iKey) return;
    TFileName path;
    MediaItem trashDummy;
    Mem::FillZ(&trashDummy, sizeof(trashDummy));
    MediaItem* mp = &trashDummy;
    if (iJob.iItem <= -2)
        {
        iGal.TrashPath(-2 - iJob.iItem, path);
        TInt dot = path.LocateReverse('.');
        if (dot >= 0) trashDummy.kind = (u8)kindFromName((const wch*)path.Ptr() + dot, path.Length() - dot);
        }
    else
        {
        iGal.PathOf(iJob.iItem, path);
        mp = &lib.item(iJob.iItem);
        }
    MediaItem& m = *mp;
    iStartUs = UiNowUs();
    iOrient = 1;
    iFromPreview = EFalse;
    RFile f;
    TInt err = f.Open(iFs, path, EFileRead | EFileShareReadersOnly);
    if (err != KErrNone) { Fail(); return; }
    CleanupClosePushL(f);
    if (m.kind == kVideo)
        {
        // no frame grabbing here (it needs the video player); the grid draws a video tile.
        // While the file is open, learn its length for the badge.
        TFileReader r(f);
        Mp4Info info;
        if (parseMp4(r, info, 2 * 1024 * 1024))
            {
            m.durMs = info.durationMs;
            m.w = (u16)info.width;
            m.h = (u16)info.height;
            }
        CleanupStack::PopAndDestroy(&f);
        Fail();
        return;
        }
    // the head of the file: EXIF, its preview, the SOF size
    HBufC8* head = HBufC8::NewLC(KHeadBytes);
    TPtr8 hp = head->Des();
    f.Read(hp, KHeadBytes);
    JpegInfo ji;
    clearJpegInfo(ji);
    u32 need = 0;
    TInt r = parseJpeg(hp.Ptr(), hp.Length(), ji, &need);
    if (r != kJpegNotJpeg)
        {
        iOrient = ji.orientation;
        if (ji.width > 0)
            {
            TBool swap = orientSwapsAxes(ji.orientation);
            m.w = (u16)Min(65535, swap ? ji.height : ji.width);
            m.h = (u16)Min(65535, swap ? ji.width : ji.height);
            }
        if (ji.thumbOffset && ji.thumbLength > 100 && ji.thumbLength < 200000)
            {
            iData = HBufC8::NewL(ji.thumbLength);
            TPtr8 dp = iData->Des();
            if (f.Read(ji.thumbOffset, dp, ji.thumbLength) == KErrNone && dp.Length() == (TInt)ji.thumbLength
                && dp.Length() > 2 && dp[0] == 0xFF && dp[1] == 0xD8)
                {
                TRAP(err, iDec = CImageDecoder::DataNewL(iFs, *iData, CImageDecoder::EOptionAlwaysThread));
                if (err == KErrNone) iFromPreview = ETrue;
                }
            if (!iDec) { delete iData; iData = NULL; }
            }
        }
    CleanupStack::PopAndDestroy(head);
    CleanupStack::PopAndDestroy(&f);
    if (!iDec)
        {
        TRAP(err, iDec = CImageDecoder::FileNewL(iFs, path, CImageDecoder::EOptionAlwaysThread));
        if (err != KErrNone || !iDec) { Fail(); return; }
        }
    const TFrameInfo& fi = iDec->FrameInfo(0);
    TSize full = fi.iOverallSizeInPixels;
    if (!iFromPreview && full.iWidth > 0 && m.w == 0)
        {
        m.w = (u16)Min(65535, full.iWidth);
        m.h = (u16)Min(65535, full.iHeight);
        }
    // smallest reduction that still covers 96 px on the short side
    TInt k = 0;
    TBool scalable = (fi.iFlags & TFrameInfo::EFullyScaleable) || r != kJpegNotJpeg;
    if (scalable)
        while (k < 3 && Min(full.iWidth, full.iHeight) >> (k + 1) >= kThumbSide) k++;
    TSize ds((full.iWidth + (1 << k) - 1) >> k, (full.iHeight + (1 << k) - 1) >> k);
    if (!scalable && full.iWidth * full.iHeight > 4000000) { Fail(); return; }   // too big to decode whole
    iBmp = NewBitmapL(ds);
    if (UiNowUs() - iStartUs > 500000) UiLog(_L("thumbs: slow start %d ms"), (TInt)((UiNowUs() - iStartUs) / 1000));
    iDec->Convert(&iStatus, *iBmp, 0);
    SetActive();
    }

void CThumbs::FinishL()
    {
    CFbsBitmap* src = iBmp;
    CFbsBitmap* turned = OrientedCopyL(*iBmp, iOrient);
    if (turned) src = turned;
    CleanupStack::PushL(turned);
    MakeThumb(*src, i565);
    CleanupStack::PopAndDestroy(turned);
    iCache.put(iJob.iKey, i565);
    CFbsBitmap* nb = ThumbBitmapL(i565, iSide);
    MemPut(iJob.iKey, nb);
    if (++iSinceSave >= 40) Flush();
    }

void CThumbs::RunL()
    {
    if (!iDec)
        {
        // a kick: start the next job
        TInt64 t0 = UiNowUs();
        StartNextL();
        if (UiNowUs() - t0 > 300000) UiLog(_L("thumbs: start took %d ms"), (TInt)((UiNowUs() - t0) / 1000));
        if (!iDec) Kick();
        return;
        }
    TInt err = iStatus.Int();
    if (err == KErrUnderflow)
        {
        // more data wanted: a file decoder can continue
        iDec->ContinueConvert(&iStatus);
        SetActive();
        return;
        }
    if (err == KErrNone)
        {
        TRAP(err, FinishL());
        }
    if (err != KErrNone)
        {
        UiLog(_L("thumbs: decode failed %d"), err);
        Fail();
        }
    else
        {
        u64 k = iJob.iKey;
        Cleanup();
        iJob.iKey = 0;
        iObs.ThumbReady(k);
        }
    if (UiNowUs() - iStartUs > KDecodeTimeoutUs) UiLog(_L("thumbs: slow decode"));
    Kick();
    }

TInt CThumbs::RunError(TInt aErr)
    {
    UiLog(_L("thumbs: error %d"), aErr);
    if (iDec || iJob.iKey) Fail();
    Kick();
    return KErrNone;
    }

void CThumbs::DoCancel()
    {
    if (iDec) iDec->Cancel();
    else
        {
        // a pending kick completes at once; nothing to cancel
        }
    }
