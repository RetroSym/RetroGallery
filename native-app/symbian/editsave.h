// editsave: writes the edited copy of a photo. Decodes the original at the largest
// size that fits in memory (long side up to about 4000 pixels), applies the EXIF turn and
// the edit recipe in strips at idle priority, and encodes a JPEG beside the original.
#ifndef RG_EDITSAVE_H
#define RG_EDITSAVE_H
#include <e32base.h>
#include <f32file.h>
#include <imageconversion.h>
#include "../core/render.h"

class MEditSaveObserver
    {
public:
    virtual void SaveProgress(TInt aPermille) = 0;
    virtual void SaveDone(TInt aErr, const TDesC& aPath) = 0;
    };

class CEditSaver : public CActive
    {
public:
    static CEditSaver* NewL(RFs& aFs, MEditSaveObserver& aObs);
    ~CEditSaver();
    // aOrient: the original's EXIF orientation (1..8)
    void StartL(const TDesC& aSrc, const TDesC& aDst, const gl::EditRecipe& aRecipe, TInt aOrient);
    void Stop();
private:
    CEditSaver(RFs& aFs, MEditSaveObserver& aObs);
    void RunL();
    void DoCancel();
    TInt RunError(TInt aErr);
    void DecodeL();
    void RenderSetupL();
    void EncodeL();
    void Finish(TInt aErr);
    void Kick();
    enum { EIdle, EDecode, ERender, EEncode };
    RFs& iFs;
    MEditSaveObserver& iObs;
    TInt iState;
    TFileName iSrc, iDst, iTmp;
    gl::EditRecipe iRecipe;
    TInt iReduce;
    TBool iStarted;
    CImageDecoder* iDec;
    CImageEncoder* iEnc;
    CFrameImageData* iFrame;
    CFbsBitmap* iIn;
    CFbsBitmap* iOut;
    gl::Renderer iRender;
    TUint32 iHist[256];
    };
#endif
