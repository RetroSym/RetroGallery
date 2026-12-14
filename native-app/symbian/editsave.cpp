#include "editsave.h"
#include "bmputil.h"
#include "ui_log.h"
#include "../core/exif.h"

using namespace gl;

_LIT8(KJpegMime, "image/jpeg");
const TInt KMaxLong = 4096;       // long side of the saved copy
const TInt KRowsPerStep = 48;

CEditSaver* CEditSaver::NewL(RFs& aFs, MEditSaveObserver& aObs)
    {
    return new (ELeave) CEditSaver(aFs, aObs);
    }

CEditSaver::CEditSaver(RFs& aFs, MEditSaveObserver& aObs)
    : CActive(EPriorityIdle), iFs(aFs), iObs(aObs)
    {
    CActiveScheduler::Add(this);
    }

CEditSaver::~CEditSaver()
    {
    Stop();
    }

void CEditSaver::Stop()
    {
    Cancel();
    delete iDec; iDec = NULL;
    delete iEnc; iEnc = NULL;
    delete iFrame; iFrame = NULL;
    delete iIn; iIn = NULL;
    delete iOut; iOut = NULL;
    if (iTmp.Length()) { iFs.Delete(iTmp); iTmp.Zero(); }
    iState = EIdle;
    }

void CEditSaver::StartL(const TDesC& aSrc, const TDesC& aDst, const EditRecipe& aRecipe, TInt aOrient)
    {
    Stop();
    iSrc.Copy(aSrc);
    iDst.Copy(aDst);
    iRecipe = aRecipe;
    // fold the EXIF turn into the recipe: the recipe works on the upright picture
    // (mirror then turn, see orientationOps), the decoder gives the stored one
    TInt deg = 0;
    bool mir = false;
    orientationOps(aOrient, deg, mir);
    TInt q = deg / 90;
    TInt user = aRecipe.quarterTurns & 3;
    if (aRecipe.flip) { iRecipe.quarterTurns = (user - q) & 3; iRecipe.flip = mir ? 0 : 1; }
    else { iRecipe.quarterTurns = (user + q) & 3; iRecipe.flip = mir ? 1 : 0; }
    iReduce = -1;
    DecodeL();
    }

void CEditSaver::DecodeL()
    {
    delete iDec; iDec = NULL;
    delete iIn; iIn = NULL;
    iDec = CImageDecoder::FileNewL(iFs, iSrc, CImageDecoder::EOptionAlwaysThread);
    const TFrameInfo& fi = iDec->FrameInfo(0);
    TSize s = fi.iOverallSizeInPixels;
    if (iReduce < 0)
        {
        iReduce = 0;
        while (iReduce < 3 && (Max(s.iWidth, s.iHeight) >> iReduce) > KMaxLong) iReduce++;
        }
    TSize ds((s.iWidth + (1 << iReduce) - 1) >> iReduce, (s.iHeight + (1 << iReduce) - 1) >> iReduce);
    UiLog(_L("editsave: decode %dx%d at 1/%d"), s.iWidth, s.iHeight, 1 << iReduce);
    TRAPD(err, iIn = NewBitmapL(ds));
    while (err == KErrNoMemory && iReduce < 3)
        {
        iReduce++;
        ds = TSize((s.iWidth + (1 << iReduce) - 1) >> iReduce, (s.iHeight + (1 << iReduce) - 1) >> iReduce);
        TRAP(err, iIn = NewBitmapL(ds));
        }
    User::LeaveIfError(err);
    iDec->Convert(&iStatus, *iIn, 0);
    iState = EDecode;
    SetActive();
    }

void CEditSaver::RenderSetupL()
    {
    delete iDec; iDec = NULL;
    TSize is = iIn->SizeInPixels();
    TInt ow, oh;
    recipeOutSize(iRecipe, is.iWidth, is.iHeight, ow, oh);
    delete iOut; iOut = NULL;
    TRAPD(err, iOut = NewBitmapL(TSize(ow, oh)));
    if (err == KErrNoMemory && iReduce < 3)
        {
        // not enough room for both pictures: a smaller copy
        iReduce++;
        DecodeL();
        return;
        }
    User::LeaveIfError(err);
    iStarted = EFalse;
    // the Auto look reads a histogram of the picture
    {
    TBmpLock lock(*iIn);
    Image in = BmpImage(*iIn);
    histogram(in, (u32*)iHist, 4);
    }
    iState = ERender;
    Kick();
    }

void CEditSaver::Kick()
    {
    TRequestStatus* st = &iStatus;
    iStatus = KRequestPending;
    SetActive();
    User::RequestComplete(st, KErrNone);
    }

void CEditSaver::EncodeL()
    {
    delete iIn; iIn = NULL;          // free the big source before the encoder runs
    iTmp.Copy(iDst);
    iTmp.Append(_L(".tmp"));
    iFs.Delete(iTmp);
    iEnc = CImageEncoder::FileNewL(iFs, iTmp, KJpegMime, CImageEncoder::EOptionAlwaysThread);
    iFrame = CFrameImageData::NewL();
    TJpegImageData* jd = new (ELeave) TJpegImageData;
    jd->iSampleScheme = TJpegImageData::EColor420;
    jd->iQualityFactor = 92;
    TInt err = iFrame->AppendImageData(jd);
    if (err != KErrNone) { delete jd; User::Leave(err); }
    iEnc->Convert(&iStatus, *iOut, iFrame);
    iState = EEncode;
    SetActive();
    }

void CEditSaver::RunL()
    {
    TInt err = iStatus.Int();
    switch (iState)
        {
    case EDecode:
        if (err == KErrUnderflow) { iDec->ContinueConvert(&iStatus); SetActive(); return; }
        if (err == KErrNoMemory && iReduce < 3) { delete iIn; iIn = NULL; iReduce++; DecodeL(); return; }
        User::LeaveIfError(err);
        iObs.SaveProgress(200);
        RenderSetupL();
        return;
    case ERender:
        {
        TBool fin = EFalse;
            {
            TBmpLock lock(*iOut);
            Image in = BmpImage(*iIn);
            Image out = BmpImage(*iOut);
            if (!iStarted)
                {
                if (!iRender.start(in, iRecipe, out, (const u32*)iHist)) User::Leave(KErrNoMemory);
                iStarted = ETrue;
                }
            else iRender.rebind(in.px, out.px);
            fin = iRender.step(KRowsPerStep);
            }
        iObs.SaveProgress(200 + iRender.progress() * 6 / 10);
        if (fin) { iObs.SaveProgress(850); EncodeL(); }
        else Kick();
        }
        return;
    case EEncode:
        {
        delete iEnc; iEnc = NULL;
        delete iFrame; iFrame = NULL;
        User::LeaveIfError(err);
        // the copy keeps the original's date, so it sorts beside it
        TEntry e;
        if (iFs.Entry(iSrc, e) == KErrNone) iFs.SetModified(iTmp, e.iModified);
        User::LeaveIfError(iFs.Rename(iTmp, iDst));
        iTmp.Zero();
        Finish(KErrNone);
        }
        return;
    default:
        return;
        }
    }

TInt CEditSaver::RunError(TInt aErr)
    {
    Finish(aErr);
    return KErrNone;
    }

void CEditSaver::Finish(TInt aErr)
    {
    TFileName dst(iDst);
    Stop();
    if (aErr != KErrNone) UiLog(_L("editsave: failed %d"), aErr);
    iObs.SaveDone(aErr, dst);
    }

void CEditSaver::DoCancel()
    {
    if (iDec) iDec->Cancel();
    if (iEnc) iEnc->Cancel();
    if (iStatus == KRequestPending) { TRequestStatus* st = &iStatus; User::RequestComplete(st, KErrCancel); }
    }
