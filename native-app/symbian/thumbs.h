// thumbs: grid thumbnails. Three levels, fastest first:
//   memory  - ready bitmaps at the grid's cell size (LRU), drawn with one BitBlt
//   disk    - 96x96 RGB565 records in one file (core/thumbcache): one seek + one read
//   decode  - the camera's own small preview inside the JPEG (EXIF IFD1, 160x120 on the
//             808), decoded off the UI thread by ICL (EOptionAlwaysThread); pictures
//             without one are decoded at 1/8 size. A 38 MP photo is never decoded whole.
// The newest request wins: what is on screen now is made first, what scrolled away is
// dropped from the queue.
#ifndef RG_THUMBS_H
#define RG_THUMBS_H
#include <e32base.h>
#include <f32file.h>
#include <fbs.h>
#include <imageconversion.h>
#include "../core/thumbcache.h"

class CGallery;

class MThumbObserver
    {
public:
    virtual void ThumbReady(gl::u64 aKey) = 0;
    };

class CRFileStore;

class CThumbs : public CActive
    {
public:
    static CThumbs* NewL(CGallery& aGal, MThumbObserver& aObs);
    ~CThumbs();
    void SetCellSize(TInt aSide);           // drops the memory level when it changes
    TInt CellSize() const { return iSide; }
    // a frame starts: how many disk reads it may do (few while scrolling fast)
    void BeginFrame(TBool aMoving) { iDiskBudget = aMoving ? 4 : 24; }
    // bitmap for a library item, NULL while it is being made. aWant: queue it if missing
    CFbsBitmap* Get(TInt aItem, TBool aWant = ETrue);
    // the same picture made smoothly at another square size (album covers, the
    // viewer's strip), built from the disk record, never stretched from the
    // grid bitmap. NULL until the record exists (it is queued like Get)
    CFbsBitmap* GetSized(TInt aItem, TInt aSide, TBool aWant = ETrue);
    // pictures of files that are not in the library (Recently Deleted): aEntry is the
    // trash index, the key is TrashKey(aEntry). Same levels as Get.
    CFbsBitmap* GetTrash(TInt aEntry, TBool aWant = ETrue);
    TBool TrashFailed(TInt aEntry) const;
    gl::u64 TrashKey(TInt aEntry) const;
    TBool Failed(TInt aItem) const;          // no thumbnail possible (draw a placeholder)
    void Pause(TBool aPause);                // e.g. while a full photo decodes
    void LibraryChanged();                   // item indices moved: the queue is stale
    void Flush();                            // save the disk index
    void Forget(gl::u64 aKey);               // an edited / deleted file
    TInt Pending() const { return iQueue.Count(); }
private:
    CThumbs(CGallery& aGal, MThumbObserver& aObs);
    void ConstructL();
    void RunL();
    void DoCancel();
    TInt RunError(TInt aErr);
    void Kick();
    void StartNextL();
    void FinishL();
    void Fail();
    void Cleanup();
    CFbsBitmap* MemFind(gl::u64 aKey);
    void MemPut(gl::u64 aKey, CFbsBitmap* aBmp);
    void MemClear();

    CGallery& iGal;
    MThumbObserver& iObs;
    RFs& iFs;
    CRFileStore* iStore;
    gl::ThumbCache iCache;
    TInt iSide;
    TInt iDiskBudget;
    TBool iPaused;
    TInt iSinceSave;
    // memory level
    struct TMem { gl::u64 iKey; CFbsBitmap* iBmp; TUint32 iUse; };
    RArray<TMem> iMem;
    struct TSized { gl::u64 iKey; TInt iSide; CFbsBitmap* iBmp; TUint32 iUse; };
    RArray<TSized> iSized;
    void SizedClear();
    void Enqueue(gl::u64 aKey, TInt aItem);
    TBool IsFailed(gl::u64 aKey) const;
    TUint32 iClock;
    // queue (newest last) and failures
    struct TJob { gl::u64 iKey; TInt iItem; };
    RArray<TJob> iQueue;
    RArray<gl::u64> iFailed;
    // the decode in flight
    CImageDecoder* iDec;
    HBufC8* iData;                           // EXIF preview bytes (decoder reads them)
    CFbsBitmap* iBmp;
    TJob iJob;
    TInt iOrient;
    TBool iFromPreview;
    TInt64 iStartUs;
    gl::u16* i565;
    };
#endif
