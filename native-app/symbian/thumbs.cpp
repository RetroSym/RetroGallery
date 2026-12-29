// thumbs: see thumbs.h
#include "thumbs.h"
#include "gallery.h"
#include "bmputil.h"
#include "ui_log.h"
#include "../core/exif.h"
#include "../core/mp4info.h"
#include "../core/trash.h"
#include <bitdev.h>
#include <bitstd.h>

// The phone's Thumbnail Manager (Symbian^3 / Belle, thumbnailmanager.dll). It makes
// pictures of videos with the phone's own decoders and keeps them in the system
// thumbnail database that the stock Photos app fills too, so most come back at once.
// Loaded at run time (see tnmapi.h): no SDK files needed, and no DLL is required to start.
#include "tnmapi.h"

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

const TUid KRgJpegType = { 0x101F45D8 };       // ICL's JPEG image type (KImageTypeJPGUid)
const TInt KTnmMax = 2;                         // Thumbnail Manager requests in flight
const TInt KQuietUs = 600000;                   // no background work this soon after a scroll


class CTnmBridge : public CBase, public rgtnm::MObserver
    {
public:
    // leaves when the phone has no Thumbnail Manager (S60 3rd Edition) or it won't start
    static CTnmBridge* NewL(CThumbs& aOwner)
        {
        CTnmBridge* self = new (ELeave) CTnmBridge(aOwner);
        CleanupStack::PushL(self);
        self->ConstructL();
        CleanupStack::Pop(self);
        return self;
        }
    ~CTnmBridge()
        {
        delete iMgr;          // cancels what is still pending
        iReqs.Close();
        iLib.Close();         // after the manager: its code lives in the DLL
        }
    TInt Count() const { return iReqs.Count(); }
    TBool Has(u64 aKey) const
        {
        for (TInt i = 0; i < iReqs.Count(); i++) if (iReqs[i].iJob.iKey == aKey) return ETrue;
        return EFalse;
        }
    void SetForeground(u64 aKey)
        {
        for (TInt i = 0; i < iReqs.Count(); i++) if (iReqs[i].iJob.iKey == aKey) iReqs[i].iJob.iBg = EFalse;
        }
    void RequestL(const TDesC& aPath, const TThumbJob& aJob)
        {
        rgtnm::CSource* src = iSourceNewL(aPath, KNullDesC);
        CleanupStack::PushL(src);
        TReq r;
        r.iJob = aJob;
        r.iId = iMgr->GetThumbnailL(*src, NULL, CActive::EPriorityStandard);
        CleanupStack::PopAndDestroy(src);
        iReqs.AppendL(r);
        }
    // rgtnm::MObserver
    void ThumbnailPreviewReady(rgtnm::MData& /*aThumbnail*/, rgtnm::TRequestId /*aId*/) {}
    void ThumbnailReady(TInt aError, rgtnm::MData& aThumbnail, rgtnm::TRequestId aId)
        {
        for (TInt i = 0; i < iReqs.Count(); i++)
            {
            if (iReqs[i].iId != aId) continue;
            TThumbJob job = iReqs[i].iJob;
            iReqs.Remove(i);
            iOwner.TnmDone(job, aError, aError == KErrNone ? aThumbnail.Bitmap() : NULL);
            return;
            }
        }
private:
    CTnmBridge(CThumbs& aOwner) : iOwner(aOwner) {}
    void ConstructL()
        {
        _LIT(KTnmDll, "thumbnailmanager.dll");
        User::LeaveIfError(iLib.Load(KTnmDll));
        rgtnm::TManagerNewL mgrNewL = (rgtnm::TManagerNewL)iLib.Lookup(rgtnm::KOrdManagerNewL);
        iSourceNewL = (rgtnm::TSourceNewL)iLib.Lookup(rgtnm::KOrdSourceNewL);
        if (!mgrNewL || !iSourceNewL) User::Leave(KErrNotSupported);
        iMgr = mgrNewL(*this);
        if (!iMgr) User::Leave(KErrNotSupported);
        iMgr->SetDisplayModeL(EColor16MU);
        iMgr->SetQualityPreferenceL(rgtnm::CManager::EOptimizeForPerformance);
        iMgr->SetFlagsL(rgtnm::CManager::ECropToAspectRatio);
        iMgr->SetThumbnailSizeL(rgtnm::EGrid);     // the grid size for the file's type
        }
    struct TReq { rgtnm::TRequestId iId; TThumbJob iJob; };
    CThumbs& iOwner;
    RLibrary iLib;
    rgtnm::TSourceNewL iSourceNewL;
    rgtnm::CManager* iMgr;
    RArray<TReq> iReqs;
    };

// a 32-bit copy of a bitmap in another display mode (MakeThumb reads 32-bit pixels)
static CFbsBitmap* Copy16MUL(CFbsBitmap& aSrc)
    {
    CFbsBitmap* out = NewBitmapL(aSrc.SizeInPixels(), EColor16MU);
    CleanupStack::PushL(out);
    CFbsBitmapDevice* dev = CFbsBitmapDevice::NewL(out);
    CleanupStack::PushL(dev);
    CFbsBitGc* gc = NULL;
    User::LeaveIfError(dev->CreateContext(gc));
    gc->BitBlt(TPoint(0, 0), &aSrc);
    delete gc;
    CleanupStack::PopAndDestroy(dev);
    CleanupStack::Pop(out);
    return out;
    }

// ------------------------------------------------------------------ a decode slot
CThumbSlot::CThumbSlot(CThumbs& aOwner) : CActive(EPriorityLow), iOwner(aOwner)
    {
    CActiveScheduler::Add(this);
    }

CThumbSlot::~CThumbSlot()
    {
    Cancel();
    Cleanup();
    }

void CThumbSlot::Kick()
    {
    if (Busy()) return;
    // run StartNextL from RunL (never inside a draw)
    TRequestStatus* s = &iStatus;
    iStatus = KRequestPending;
    SetActive();
    User::RequestComplete(s, KErrNone);
    }

void CThumbSlot::StartConvert()
    {
    iDec->Convert(&iStatus, *iBmp, 0);
    SetActive();
    }

void CThumbSlot::Cleanup()
    {
    delete iDec;
    iDec = NULL;
    delete iData;
    iData = NULL;
    delete iBmp;
    iBmp = NULL;
    }

void CThumbSlot::RunL()
    {
    if (!iDec)
        {
        // a kick: start the next job
        TInt64 t0 = UiNowUs();
        TBool more = iOwner.StartNextL(*this);
        if (UiNowUs() - t0 > 300000) UiLog(_L("thumbs: start took %d ms"), (TInt)((UiNowUs() - t0) / 1000));
        // nothing decodes here (a video went to the Thumbnail Manager, a file failed, or the
        // background walk skipped items that are done): try the next one. Nothing to do: rest.
        if (!iDec && more) iOwner.Kick();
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
    iOwner.SlotDone(*this, err);
    }

TInt CThumbSlot::RunError(TInt aErr)
    {
    UiLog(_L("thumbs: error %d"), aErr);
    if (iJob.iKey) iOwner.Fail(iJob);
    iJob.iKey = 0;
    Cleanup();
    iOwner.Kick();
    return KErrNone;
    }

void CThumbSlot::DoCancel()
    {
    if (iDec) iDec->Cancel();
    // a pending kick completes at once; nothing to cancel
    }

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
    : iGal(aGal), iObs(aObs), iFs(aGal.Fs()), iSide(88), iDiskBudget(24)
    {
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
    for (TInt i = 0; i < KSlots; i++) iSlot[i] = new (ELeave) CThumbSlot(*this);
    iWalkTimer = CPeriodic::NewL(CActive::EPriorityIdle);
    }

CThumbs::~CThumbs()
    {
    for (TInt i = 0; i < KSlots; i++) delete iSlot[i];
    delete iWalkTimer;
    delete iTnm;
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

void CThumbs::BeginFrame(TBool aMoving)
    {
    iDiskBudget = aMoving ? 4 : 24;
    if (aMoving) iMovedUs = UiNowUs();
    }

TBool CThumbs::InFlight(u64 aKey) const
    {
    for (TInt i = 0; i < KSlots; i++)
        if (iSlot[i] && iSlot[i]->iDec && iSlot[i]->iJob.iKey == aKey) return ETrue;
    return iTnm && iTnm->Has(aKey);
    }

void CThumbs::Enqueue(u64 aKey, TInt aItem)
    {
    if (InFlight(aKey))
        {
        // being made (maybe by the background walk): tell the screen when it is ready
        for (TInt i = 0; i < KSlots; i++)
            if (iSlot[i] && iSlot[i]->iJob.iKey == aKey) iSlot[i]->iJob.iBg = EFalse;
        if (iTnm) iTnm->SetForeground(aKey);
        return;
        }
    // to the end of the queue (newest = next)
    for (TInt i = 0; i < iQueue.Count(); i++)
        if (iQueue[i].iKey == aKey) { iQueue.Remove(i); break; }
    if (iQueue.Count() >= KQueueMax) iQueue.Remove(0);
    TThumbJob j;
    j.iKey = aKey;
    j.iItem = aItem;
    j.iBg = EFalse;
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
    iWalk = 0;               // new files may have come: walk the library again
    iWalkDone = EFalse;
    Kick();
    }

void CThumbs::Pause(TBool aPause)
    {
    iPaused = aPause;
    if (!aPause) Kick();
    }

// ------------------------------------------------------------------ the worker
void CThumbs::Kick()
    {
    if (iPaused) return;
    if (!iQueue.Count() && iWalkDone) return;
    for (TInt i = 0; i < KSlots; i++)
        if (iSlot[i] && !iSlot[i]->Busy()) iSlot[i]->Kick();
    }

void CThumbs::Fail(const TThumbJob& aJob)
    {
    iFailed.Append(aJob.iKey);
    if (!aJob.iBg) iObs.ThumbReady(aJob.iKey);      // draws the placeholder
    }

// the next job: what the screen asked for first, then (when the screen is still)
// the next library item that has no picture yet
TBool CThumbs::NextJob(TThumbJob& aJob)
    {
    Library& lib = iGal.Lib();
    TBool tnmFull = iTnm && iTnm->Count() >= KTnmMax;
    // what the screen asked for, newest first. Videos wait while the Thumbnail Manager
    // has its hands full (TnmDone kicks again)
    for (TInt i = iQueue.Count() - 1; i >= 0; i--)
        {
        aJob = iQueue[i];
        TBool valid;
        if (aJob.iItem <= -2)
            {
            TInt en = -2 - aJob.iItem;
            valid = en < iGal.Trash().count() && TrashKey(en) == aJob.iKey;
            }
        else valid = aJob.iItem >= 0 && aJob.iItem < lib.count() && lib.key(aJob.iItem) == aJob.iKey;
        if (!valid || iCache.has(aJob.iKey) || InFlight(aJob.iKey)) { iQueue.Remove(i); continue; }
        if (tnmFull && aJob.iItem >= 0 && lib.item(aJob.iItem).kind == kVideo) continue;
        iQueue.Remove(i);
        return ETrue;
        }
    if (iWalkDone) return EFalse;
    if (UiNowUs() - iMovedUs < KQuietUs)
        {
        // the list moved a moment ago: come back when it has been still for a while
        if (iWalkTimer && !iWalkTimer->IsActive())
            iWalkTimer->Start(KQuietUs, KQuietUs, TCallBack(WalkCb, this));
        return EFalse;
        }
    for (; iWalk < lib.count(); iWalk++)
        {
        u64 k = lib.key(iWalk);
        if (iCache.has(k) || IsFailed(k) || InFlight(k)) continue;
        if (lib.item(iWalk).kind == kVideo)
            {
            if (!iTnm) continue;                 // would only fail
            if (tnmFull) return EFalse;          // TnmDone kicks again
            }
        aJob.iKey = k;
        aJob.iItem = iWalk++;
        aJob.iBg = ETrue;
        return ETrue;
        }
    iWalkDone = ETrue;
    UiLog(_L("thumbs: background pass done, %d on disk"), iCache.count());
    Flush();
    return EFalse;
    }

TInt CThumbs::WalkCb(TAny* aSelf)
    {
    CThumbs* self = (CThumbs*)aSelf;
    self->iWalkTimer->Cancel();
    self->Kick();
    return 0;
    }

TBool CThumbs::StartNextL(CThumbSlot& aSlot)
    {
    if (iPaused) return EFalse;
    if (!iTnmTried)
        {
        iTnmTried = ETrue;
        TRAPD(err, iTnm = CTnmBridge::NewL(*this));
        UiLog(_L("thumbs: Thumbnail Manager %d"), err);
        }
    TThumbJob job;
    job.iKey = 0;
    if (!NextJob(job)) return EFalse;
    Library& lib = iGal.Lib();
    TFileName path;
    MediaItem trashDummy;
    Mem::FillZ(&trashDummy, sizeof(trashDummy));
    MediaItem* mp = &trashDummy;
    if (job.iItem <= -2)
        {
        iGal.TrashPath(-2 - job.iItem, path);
        TInt dot = path.LocateReverse('.');
        if (dot >= 0) trashDummy.kind = (u8)kindFromName((const wch*)path.Ptr() + dot, path.Length() - dot);
        }
    else
        {
        iGal.PathOf(job.iItem, path);
        mp = &lib.item(job.iItem);
        }
    MediaItem& m = *mp;
    TInt64 startUs = UiNowUs();
    RFile f;
    TInt err = f.Open(iFs, path, EFileRead | EFileShareReadersOnly);
    if (err != KErrNone) { Fail(job); return ETrue; }
    CleanupClosePushL(f);
    if (m.kind == kVideo)
        {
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
        // the picture comes from the phone's Thumbnail Manager; without it, a film tile
        if (!TnmRequest(path, ETrue, job)) Fail(job);
        return ETrue;
        }
    aSlot.iJob = job;
    aSlot.iStartUs = startUs;
    aSlot.iOrient = 1;
    aSlot.iFromPreview = EFalse;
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
        aSlot.iOrient = ji.orientation;
        if (ji.width > 0)
            {
            TBool swap = orientSwapsAxes(ji.orientation);
            m.w = (u16)Min(65535, swap ? ji.height : ji.width);
            m.h = (u16)Min(65535, swap ? ji.width : ji.height);
            }
        if (ji.thumbOffset && ji.thumbLength > 100 && ji.thumbLength < 200000)
            {
            aSlot.iData = HBufC8::NewL(ji.thumbLength);
            TPtr8 dp = aSlot.iData->Des();
            if (f.Read(ji.thumbOffset, dp, ji.thumbLength) == KErrNone && dp.Length() == (TInt)ji.thumbLength
                && dp.Length() > 2 && dp[0] == 0xFF && dp[1] == 0xD8)
                {
                // a 160x120 preview decodes in a few ms: no decoder thread, and naming the
                // JPEG type skips the format sniffing that makes a decoder slow to open
                TRAP(err, aSlot.iDec = CImageDecoder::DataNewL(iFs, *aSlot.iData, CImageDecoder::EOptionNone, KRgJpegType));
                if (err != KErrNone || !aSlot.iDec)
                    TRAP(err, aSlot.iDec = CImageDecoder::DataNewL(iFs, *aSlot.iData, CImageDecoder::EOptionNone));
                if (err == KErrNone && aSlot.iDec) aSlot.iFromPreview = ETrue;
                }
            if (!aSlot.iDec) { delete aSlot.iData; aSlot.iData = NULL; }
            }
        }
    CleanupStack::PopAndDestroy(head);
    CleanupStack::PopAndDestroy(&f);
    if (!aSlot.iDec)
        {
        // the whole file at a reduced size: its own thread, so the screen keeps moving
        if (r != kJpegNotJpeg)
            TRAP(err, aSlot.iDec = CImageDecoder::FileNewL(iFs, path, CImageDecoder::EOptionAlwaysThread, KRgJpegType));
        if (!aSlot.iDec)
            TRAP(err, aSlot.iDec = CImageDecoder::FileNewL(iFs, path, CImageDecoder::EOptionAlwaysThread));
        if (err != KErrNone || !aSlot.iDec)
            {
            aSlot.iDec = NULL;
            aSlot.iJob.iKey = 0;
            if (!TnmRequest(path, EFalse, job)) Fail(job);     // a format ICL can't open
            return ETrue;
            }
        }
    const TFrameInfo& fi = aSlot.iDec->FrameInfo(0);
    TSize full = fi.iOverallSizeInPixels;
    if (!aSlot.iFromPreview && full.iWidth > 0 && m.w == 0)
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
    if (!scalable && full.iWidth * full.iHeight > 4000000)
        {
        // too big to decode whole here
        aSlot.Cleanup();
        aSlot.iJob.iKey = 0;
        if (!TnmRequest(path, EFalse, job)) Fail(job);
        return ETrue;
        }
    aSlot.iBmp = NewBitmapL(ds);
    if (UiNowUs() - startUs > 500000) UiLog(_L("thumbs: slow start %d ms"), (TInt)((UiNowUs() - startUs) / 1000));
    aSlot.StartConvert();
    return ETrue;
    }

void CThumbs::StoreL(const TThumbJob& aJob, CFbsBitmap& aSrc)
    {
    MakeThumb(aSrc, i565);
    iCache.put(aJob.iKey, i565);
    if (!aJob.iBg)
        {
        CFbsBitmap* nb = ThumbBitmapL(i565, iSide);
        MemPut(aJob.iKey, nb);
        }
    if (++iSinceSave >= 40) Flush();
    }

void CThumbs::FinishL(CThumbSlot& aSlot)
    {
    CFbsBitmap* src = aSlot.iBmp;
    CFbsBitmap* turned = OrientedCopyL(*aSlot.iBmp, aSlot.iOrient);
    if (turned) src = turned;
    CleanupStack::PushL(turned);
    StoreL(aSlot.iJob, *src);
    CleanupStack::PopAndDestroy(turned);
    }

void CThumbs::SlotDone(CThumbSlot& aSlot, TInt aErr)
    {
    TThumbJob job = aSlot.iJob;
    if (aErr == KErrNone)
        {
        TRAP(aErr, FinishL(aSlot));
        }
    if (UiNowUs() - aSlot.iStartUs > KDecodeTimeoutUs) UiLog(_L("thumbs: slow decode"));
    aSlot.Cleanup();
    aSlot.iJob.iKey = 0;
    if (aErr != KErrNone)
        {
        UiLog(_L("thumbs: decode failed %d"), aErr);
        Fail(job);
        }
    else if (!job.iBg) iObs.ThumbReady(job.iKey);
    Kick();
    }

// ------------------------------------------------------------------ Thumbnail Manager
TBool CThumbs::TnmRequest(const TDesC& aPath, TBool aVideo, const TThumbJob& aJob)
    {
    (void)aVideo;            // EGrid: the manager picks the grid size for the file's type
    if (!iTnm) return EFalse;
    TRAPD(err, iTnm->RequestL(aPath, aJob));
    if (err != KErrNone) { UiLog(_L("thumbs: Thumbnail Manager request %d"), err); return EFalse; }
    return ETrue;
    }

void CThumbs::StoreAnyL(const TThumbJob& aJob, CFbsBitmap& aBmp)
    {
    if (aBmp.DisplayMode() == EColor16MU || aBmp.DisplayMode() == EColor16MA) { StoreL(aJob, aBmp); return; }
    CFbsBitmap* c = Copy16MUL(aBmp);
    CleanupStack::PushL(c);
    StoreL(aJob, *c);
    CleanupStack::PopAndDestroy(c);
    }

void CThumbs::TnmDone(const TThumbJob& aJob, TInt aErr, CFbsBitmap* aBmp)
    {
    if (aErr == KErrNone && aBmp)
        {
        TRAP(aErr, StoreAnyL(aJob, *aBmp));
        }
    else if (aErr == KErrNone) aErr = KErrNotFound;
    if (aErr != KErrNone)
        {
        UiLog(_L("thumbs: Thumbnail Manager gave %d"), aErr);
        Fail(aJob);
        }
    else if (!aJob.iBg) iObs.ThumbReady(aJob.iKey);
    Kick();
    }
