// photoload: full-screen pictures for the viewer, made in steps so a 38 MP photo
// shows at once and gets sharp a moment later, and swiping never waits:
//   level 1  the camera's small preview inside the file (instant, a little soft)
//   level 2  a screen-sharp picture: from our own preview cache (a ~1600 px JPEG made the
//            first time a big photo is opened), or the original decoded at 1/2..1/8
//   level 3  detail for deep zoom: the original at 1/2 (16-bit to save memory)
// The current photo comes first, then the next and the previous one (so a swipe finds them
// ready), then detail when asked. All decoding runs in ICL's own thread.
#ifndef RG_PHOTOLOAD_H
#define RG_PHOTOLOAD_H
#include <e32base.h>
#include <fbs.h>
#include <imageconversion.h>

class CGallery;

class MPhotoObserver
    {
public:
    virtual void PhotoReady(TInt aItem, TInt aLevel) = 0;
    virtual void PhotoFailed(TInt aItem, TInt aErr) = 0;
    };

class CPhotoLoader : public CActive
    {
public:
    enum { ESlots = 3 };
    static CPhotoLoader* NewL(CGallery& aGal, MPhotoObserver& aObs, const TSize& aScreen);
    ~CPhotoLoader();
    // which items are around the viewer now (-1 = none)
    void SetItems(TInt aCur, TInt aPrev, TInt aNext);
    // the best picture so far, already turned upright (NULL: nothing yet). aFull gets the
    // whole picture's upright size, so the viewer can map zoom onto any level.
    CFbsBitmap* Picture(TInt aItem, TSize& aFull, TInt* aLevel = NULL);
    // the viewer zoomed past what level 2 shows: decode more detail for the current item
    void WantDetail(TInt aItem);
    void ScreenChanged(const TSize& aScreen);
    void Forget(TInt aItem);             // the file changed (edited, rotated): start again
    void Clear();                        // leaving the viewer: free memory
    TBool Busy() const { return iDec != NULL; }
private:
    struct TSlot
        {
        TInt iItem;
        TInt iLevel;            // best level held (0 = none)
        TInt iWant;             // highest level asked for
        TInt iFailed;           // error, 0 = fine
        TSize iFull;            // upright size of the whole picture (0 = not known yet)
        TInt iOrient;
        CFbsBitmap* iBmp;       // upright
        TBool iDetail;
        };
    CPhotoLoader(CGallery& aGal, MPhotoObserver& aObs, const TSize& aScreen);
    void ConstructL();
    void RunL();
    void DoCancel();
    TInt RunError(TInt aErr);
    void Kick();
    TBool PickJob(TInt& aSlot, TInt& aLevel);
    void StartL(TInt aSlot, TInt aLevel);
    void FinishL();
    void ReadHeadL(TSlot& aSlot, const TDesC& aPath);
    void PreviewPath(TInt aItem, TDes& aOut) const;
    void SavePreviewL(TSlot& aSlot);
    void StartPreview(TSlot& aSlot);
    void StopDecode();
    TSlot* Find(TInt aItem);
    void Reset(TSlot& aSlot);

    CGallery& iGal;
    MPhotoObserver& iObs;
    TSize iScreen;
    TSlot iSlot[ESlots];        // 0 = current, 1 = next, 2 = previous
    // in flight
    CImageDecoder* iDec;
    HBufC8* iData;
    CFbsBitmap* iOut;
    TInt iJobSlot;
    TInt iJobLevel;
    TInt iJobItem;
    TBool iJobFromCache;        // decoding our own preview (already upright)
    TBool iJobBig;              // the original is big: save a preview after level 2
    // the preview encoder, run after a level 2 decode of a big photo
    CImageEncoder* iEnc;
    HBufC8* iEncData;
    CFrameImageData* iEncFrame;
    CFbsBitmap* iEncBmp;
    TInt iEncItem;
    };
#endif
