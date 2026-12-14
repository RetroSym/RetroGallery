// photoload: see photoload.h
#include "photoload.h"
#include "gallery.h"
#include "bmputil.h"
#include "ui_log.h"
#include "../core/exif.h"
#include "../core/media.h"

using namespace gl;

_LIT8(KJpegMime, "image/jpeg");
_LIT(KPrevDir, "prev\\");
const TInt KHeadBytes = 128 * 1024;
const TInt KBigBytes = 3 * 1024 * 1024;     // originals above this get a preview file
const TInt KBigPixels = 8000000;

CPhotoLoader* CPhotoLoader::NewL(CGallery& aGal, MPhotoObserver& aObs, const TSize& aScreen)
    {
    CPhotoLoader* self = new (ELeave) CPhotoLoader(aGal, aObs, aScreen);
    CleanupStack::PushL(self);
    self->ConstructL();
    CleanupStack::Pop(self);
    return self;
    }

CPhotoLoader::CPhotoLoader(CGallery& aGal, MPhotoObserver& aObs, const TSize& aScreen)
    : CActive(EPriorityStandard), iGal(aGal), iObs(aObs), iScreen(aScreen), iJobSlot(-1)
    {
    CActiveScheduler::Add(this);
    for (TInt i = 0; i < ESlots; i++)
        {
        iSlot[i].iItem = -1;
        iSlot[i].iBmp = NULL;
        Reset(iSlot[i]);
        }
    }

void CPhotoLoader::ConstructL()
    {
    TFileName d(iGal.DataDir());
    d.Append(KPrevDir);
    iGal.Fs().MkDirAll(d);
    }

CPhotoLoader::~CPhotoLoader()
    {
    Cancel();
    StopDecode();
    for (TInt i = 0; i < ESlots; i++) Reset(iSlot[i]);
    }

void CPhotoLoader::Reset(TSlot& aSlot)
    {
    delete aSlot.iBmp;
    aSlot.iBmp = NULL;
    aSlot.iLevel = 0;
    aSlot.iWant = 2;
    aSlot.iFailed = 0;
    aSlot.iFull = TSize(0, 0);
    aSlot.iOrient = 1;
    aSlot.iDetail = EFalse;
    }

void CPhotoLoader::StopDecode()
    {
    if (iDec) iDec->Cancel();
    if (iEnc) iEnc->Cancel();
    delete iDec;
    iDec = NULL;
    delete iEnc;
    iEnc = NULL;
    delete iData;
    iData = NULL;
    delete iEncData;
    iEncData = NULL;
    delete iEncFrame;
    iEncFrame = NULL;
    delete iEncBmp;
    iEncBmp = NULL;
    delete iOut;
    iOut = NULL;
    iJobSlot = -1;
    }

CPhotoLoader::TSlot* CPhotoLoader::Find(TInt aItem)
    {
    if (aItem < 0) return NULL;
    for (TInt i = 0; i < ESlots; i++) if (iSlot[i].iItem == aItem) return &iSlot[i];
    return NULL;
    }

void CPhotoLoader::SetItems(TInt aCur, TInt aPrev, TInt aNext)
    {
    TInt want[ESlots] = { aCur, aNext, aPrev };
    // keep the slots we already hold, in their new places
    TSlot old[ESlots];
    for (TInt i = 0; i < ESlots; i++) { old[i] = iSlot[i]; iSlot[i].iBmp = NULL; }
    TBool used[ESlots] = { EFalse, EFalse, EFalse };
    for (TInt i = 0; i < ESlots; i++)
        {
        iSlot[i].iItem = -1;
        Reset(iSlot[i]);
        if (want[i] < 0) continue;
        for (TInt j = 0; j < ESlots; j++)
            if (!used[j] && old[j].iItem == want[i])
                {
                iSlot[i] = old[j];
                used[j] = ETrue;
                old[j].iBmp = NULL;
                break;
                }
        iSlot[i].iItem = want[i];
        }
    // detail only for the current one
    for (TInt i = 1; i < ESlots; i++)
        if (iSlot[i].iDetail)
            {
            // drop deep detail of a photo we swiped away from; keep level 2
            if (iSlot[i].iLevel >= 3) { delete iSlot[i].iBmp; iSlot[i].iBmp = NULL; iSlot[i].iLevel = 0; }
            iSlot[i].iDetail = EFalse;
            iSlot[i].iWant = 2;
            }
    TBool jobGone = EFalse;
    for (TInt j = 0; j < ESlots; j++)
        {
        if (old[j].iBmp) delete old[j].iBmp;
        }
    // is the decode in flight still useful?
    if (iDec)
        {
        TSlot* s = Find(iJobItem);
        if (!s) jobGone = ETrue;
        else if (iJobLevel >= 3 && s != &iSlot[0]) jobGone = ETrue;
        }
    if (jobGone)
        {
        Cancel();
        StopDecode();
        }
    else if (iDec)
        {
        TSlot* s = Find(iJobItem);
        iJobSlot = s - iSlot;
        }
    Kick();
    }

CFbsBitmap* CPhotoLoader::Picture(TInt aItem, TSize& aFull, TInt* aLevel)
    {
    TSlot* s = Find(aItem);
    if (!s || !s->iBmp) return NULL;
    aFull = s->iFull;
    if (aFull.iWidth <= 0) aFull = s->iBmp->SizeInPixels();
    if (aLevel) *aLevel = s->iLevel;
    return s->iBmp;
    }

void CPhotoLoader::WantDetail(TInt aItem)
    {
    TSlot* s = Find(aItem);
    if (!s || s->iDetail) return;
    s->iDetail = ETrue;
    s->iWant = 3;
    Kick();
    }

void CPhotoLoader::ScreenChanged(const TSize& aScreen)
    {
    iScreen = aScreen;
    }

void CPhotoLoader::Forget(TInt aItem)
    {
    TSlot* s = Find(aItem);
    if (!s) return;
    if (iDec && iJobItem == aItem) { Cancel(); StopDecode(); }
    Reset(*s);
    TFileName p;
    PreviewPath(aItem, p);
    iGal.Fs().Delete(p);
    Kick();
    }

void CPhotoLoader::Clear()
    {
    Cancel();
    StopDecode();
    for (TInt i = 0; i < ESlots; i++) { Reset(iSlot[i]); iSlot[i].iItem = -1; }
    }

void CPhotoLoader::PreviewPath(TInt aItem, TDes& aOut) const
    {
    aOut.Copy(iGal.DataDir());
    aOut.Append(KPrevDir);
    Library& lib = iGal.Lib();
    u64 k = lib.key(aItem);
    // key includes size and time, so an edited file gets a new preview
    aOut.AppendNumFixedWidth((TUint)(k >> 32), EHex, 8);
    aOut.AppendNumFixedWidth((TUint)(k & 0xFFFFFFFFu), EHex, 8);
    aOut.Append(_L(".jpg"));
    }

// ------------------------------------------------------------------ scheduling
void CPhotoLoader::Kick()
    {
    if (IsActive() || iDec || iEnc) return;
    TRequestStatus* st = &iStatus;
    iStatus = KRequestPending;
    SetActive();
    User::RequestComplete(st, KErrNone);
    }

TBool CPhotoLoader::PickJob(TInt& aSlot, TInt& aLevel)
    {
    // current to level 2, next to 2, previous to 2, then current detail
    for (TInt pass = 0; pass < 2; pass++)
        for (TInt i = 0; i < ESlots; i++)
            {
            TSlot& s = iSlot[i];
            if (s.iItem < 0 || s.iFailed) continue;
            if (s.iItem >= iGal.Lib().count()) continue;
            if (iGal.Lib().item(s.iItem).kind != kPhoto) continue;
            TInt want = pass == 0 ? Min(2, s.iWant) : s.iWant;
            if (s.iLevel < want)
                {
                aSlot = i;
                aLevel = s.iLevel + 1;
                if (aLevel == 1 && i != 0) aLevel = 2;      // neighbours skip the soft step
                return ETrue;
                }
            }
    return EFalse;
    }

void CPhotoLoader::ReadHeadL(TSlot& aSlot, const TDesC& aPath)
    {
    RFile f;
    User::LeaveIfError(f.Open(iGal.Fs(), aPath, EFileRead | EFileShareReadersOnly));
    CleanupClosePushL(f);
    HBufC8* head = HBufC8::NewLC(KHeadBytes);
    TPtr8 hp = head->Des();
    f.Read(hp, KHeadBytes);
    JpegInfo ji;
    clearJpegInfo(ji);
    u32 need = 0;
    if (parseJpeg(hp.Ptr(), hp.Length(), ji, &need) != kJpegNotJpeg)
        {
        aSlot.iOrient = ji.orientation;
        if (ji.width > 0)
            {
            TBool swap = orientSwapsAxes(ji.orientation);
            aSlot.iFull = swap ? TSize(ji.height, ji.width) : TSize(ji.width, ji.height);
            }
        if (ji.thumbOffset && ji.thumbLength > 100 && ji.thumbLength < 200000)
            {
            delete iData;
            iData = HBufC8::NewL(ji.thumbLength);
            TPtr8 dp = iData->Des();
            if (f.Read(ji.thumbOffset, dp, ji.thumbLength) != KErrNone || dp.Length() != (TInt)ji.thumbLength)
                {
                delete iData;
                iData = NULL;
                }
            }
        }
    CleanupStack::PopAndDestroy(head);
    CleanupStack::PopAndDestroy(&f);
    }

void CPhotoLoader::StartL(TInt aSlotIx, TInt aLevel)
    {
    TSlot& s = iSlot[aSlotIx];
    iJobSlot = aSlotIx;
    iJobItem = s.iItem;
    iJobLevel = aLevel;
    iJobFromCache = EFalse;
    iJobBig = EFalse;
    TFileName path;
    iGal.PathOf(s.iItem, path);
    RFs& fs = iGal.Fs();
    MediaItem& m = iGal.Lib().item(s.iItem);
    if (s.iFull.iWidth == 0 || aLevel == 1) ReadHeadL(s, path);
    if (aLevel == 2)
        {
        TFileName prev;
        PreviewPath(s.iItem, prev);
        TEntry e;
        if (fs.Entry(prev, e) == KErrNone && e.iSize > 0)
            {
            TRAPD(err, iDec = CImageDecoder::FileNewL(fs, prev, CImageDecoder::EOptionAlwaysThread));
            if (err == KErrNone) iJobFromCache = ETrue;
            }
        }
    if (aLevel == 1)
        {
        if (!iData) { s.iLevel = 1; return; }       // no preview inside: go to level 2
        TRAPD(err, iDec = CImageDecoder::DataNewL(fs, *iData, CImageDecoder::EOptionAlwaysThread));
        if (err != KErrNone) { delete iData; iData = NULL; s.iLevel = 1; return; }
        }
    else
        {
        delete iData;
        iData = NULL;
        }
    if (!iDec)
        iDec = CImageDecoder::FileNewL(fs, path, CImageDecoder::EOptionAlwaysThread);
    const TFrameInfo& fi = iDec->FrameInfo(0);
    TSize src = fi.iOverallSizeInPixels;
    TInt k = 0;
    TDisplayMode mode = EColor16MU;
    if (aLevel >= 2 && !iJobFromCache)
        {
        if (s.iFull.iWidth == 0)
            {
            TBool swap = orientSwapsAxes(s.iOrient);
            s.iFull = swap ? TSize(src.iHeight, src.iWidth) : src;
            }
        if (m.w == 0) { m.w = (u16)Min(65535, s.iFull.iWidth); m.h = (u16)Min(65535, s.iFull.iHeight); }
        TInt longScreen = Max(iScreen.iWidth, iScreen.iHeight);
        TInt shortScreen = Min(iScreen.iWidth, iScreen.iHeight);
        TInt longSrc = Max(src.iWidth, src.iHeight);
        TInt shortSrc = Min(src.iWidth, src.iHeight);
        if (aLevel == 2)
            {
            // smallest picture still about twice as sharp as the screen
            while (k < 3 && (longSrc >> (k + 1)) >= 2 * longScreen && (shortSrc >> (k + 1)) >= 2 * shortScreen) k++;
            iJobBig = m.size > (u32)KBigBytes || src.iWidth * src.iHeight > KBigPixels;
            }
        else
            {
            k = 1;
            if ((longSrc >> 1) <= Max(s.iBmp ? s.iBmp->SizeInPixels().iWidth : 0, s.iBmp ? s.iBmp->SizeInPixels().iHeight : 0))
                {
                // level 2 already shows this much: nothing more to get
                s.iLevel = 3;
                delete iDec;
                iDec = NULL;
                return;
                }
            if (src.iWidth * src.iHeight > 16000000) mode = EColor64K;
            if (longSrc <= 4096) k = 0;
            }
        if (!(fi.iFlags & TFrameInfo::EFullyScaleable) && k > 3) k = 3;
        }
    TSize ds((src.iWidth + (1 << k) - 1) >> k, (src.iHeight + (1 << k) - 1) >> k);
    iOut = NewBitmapL(ds, mode);
    iDec->Convert(&iStatus, *iOut, 0);
    SetActive();
    }

void CPhotoLoader::FinishL()
    {
    TSlot* s = Find(iJobItem);
    if (!s) return;
    CFbsBitmap* bmp = iOut;
    if (!iJobFromCache)
        {
        CFbsBitmap* turned = OrientedCopyL(*iOut, s->iOrient);
        if (turned) { delete iOut; bmp = turned; }
        }
    iOut = NULL;
    if (s->iFull.iWidth == 0) s->iFull = bmp->SizeInPixels();
    delete s->iBmp;
    s->iBmp = bmp;
    s->iLevel = iJobLevel;
    if (iJobLevel == 2 && iJobBig && !iJobFromCache && !iEnc) StartPreview(*s);
    }

void CPhotoLoader::SavePreviewL(TSlot& aSlot)
    {
    TFileName p;
    PreviewPath(aSlot.iItem, p);
    TFileName tmp(p);
    tmp.Append(_L(".tmp"));
    // the encoder reads its own handle to the bitmap, so a swipe that frees the slot's
    // bitmap can't pull it away mid-encode
    iEncBmp = new (ELeave) CFbsBitmap;
    User::LeaveIfError(iEncBmp->Duplicate(aSlot.iBmp->Handle()));
    iEncFrame = CFrameImageData::NewL();
    TJpegImageData* jd = new (ELeave) TJpegImageData;
    jd->iSampleScheme = TJpegImageData::EColor420;
    jd->iQualityFactor = 85;
    TInt err = iEncFrame->AppendImageData(jd);       // iEncFrame owns jd from here
    if (err != KErrNone) { delete jd; User::Leave(err); }
    iEnc = CImageEncoder::FileNewL(iGal.Fs(), tmp, KJpegMime, CImageEncoder::EOptionAlwaysThread);
    iEncItem = aSlot.iItem;
    iEnc->Convert(&iStatus, *iEncBmp, iEncFrame);
    SetActive();
    }

void CPhotoLoader::StartPreview(TSlot& aSlot)
    {
    TRAPD(err, SavePreviewL(aSlot));
    if (err != KErrNone)
        {
        UiLog(_L("photo: preview not saved %d"), err);
        delete iEnc;
        iEnc = NULL;
        delete iEncFrame;
        iEncFrame = NULL;
        delete iEncBmp;
        iEncBmp = NULL;
        }
    }

void CPhotoLoader::RunL()
    {
    TInt err = iStatus.Int();
    if (iEnc)
        {
        // a preview was written
        delete iEnc;
        iEnc = NULL;
        delete iEncFrame;
        iEncFrame = NULL;
        delete iEncBmp;
        iEncBmp = NULL;
        TFileName p;
        if (iEncItem >= 0 && iEncItem < iGal.Lib().count())
            {
            PreviewPath(iEncItem, p);
            TFileName tmp(p);
            tmp.Append(_L(".tmp"));
            if (err == KErrNone) iGal.Fs().Replace(tmp, p);
            else iGal.Fs().Delete(tmp);
            }
        Kick();
        return;
        }
    if (!iDec)
        {
        TInt slot = 0, level = 0;
        if (!PickJob(slot, level)) return;
        TRAPD(e, StartL(slot, level));
        if (e != KErrNone)
            {
            TSlot& s = iSlot[slot];
            UiLog(_L("photo: start level %d failed %d"), level, e);
            delete iDec;
            iDec = NULL;
            delete iOut;
            iOut = NULL;
            if (level >= 3) { s.iWant = s.iLevel; }        // out of memory for detail: stay sharp-enough
            else { s.iFailed = e; iObs.PhotoFailed(s.iItem, e); }
            }
        if (!iDec && !IsActive()) Kick();
        return;
        }
    if (err == KErrUnderflow)
        {
        iDec->ContinueConvert(&iStatus);
        SetActive();
        return;
        }
    TInt item = iJobItem, level = iJobLevel;
    if (err == KErrNone) TRAP(err, FinishL());
    delete iDec;
    iDec = NULL;
    delete iData;
    iData = NULL;
    delete iOut;
    iOut = NULL;
    TSlot* s = Find(item);
    if (err != KErrNone)
        {
        UiLog(_L("photo: level %d failed %d"), level, err);
        if (s)
            {
            if (level == 1) s->iLevel = 1;                  // soft step only: carry on
            else if (level >= 3) s->iWant = s->iLevel;
            else if (iJobFromCache)
                {
                // a broken preview file: drop it and decode the original
                TFileName p;
                PreviewPath(item, p);
                iGal.Fs().Delete(p);
                }
            else { s->iFailed = err; iObs.PhotoFailed(item, err); }
            }
        }
    else iObs.PhotoReady(item, level);
    if (!iEnc) Kick();
    }

TInt CPhotoLoader::RunError(TInt aErr)
    {
    UiLog(_L("photo: error %d"), aErr);
    StopDecode();
    Kick();
    return KErrNone;
    }

void CPhotoLoader::DoCancel()
    {
    if (iDec) iDec->Cancel();
    if (iEnc) iEnc->Cancel();
    }
