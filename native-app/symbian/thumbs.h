// thumbs: grid thumbnails. Three levels, fastest first:
//   memory  - ready bitmaps at the grid's cell size (LRU), drawn with one BitBlt
//   disk    - 96x96 RGB565 records in one file (core/thumbcache): one seek + one read
//   decode  - the camera's own small preview inside the JPEG (EXIF IFD1, 160x120 on the
//             808), decoded off the UI thread by ICL (EOptionAlwaysThread); pictures
//             without one are decoded at 1/8 size. A 38 MP photo is never decoded whole.
// The newest request wins: what is on screen now is made first, what scrolled away is
// dropped from the queue. Two decodes run side by side, and when nothing on screen is
// waiting the rest of the library is made in the background, so later scrolling is instant.
// Videos (and pictures ICL can't read) go to the phone's own Thumbnail Manager, the
// service the stock Photos app uses, loaded at run time (tnmapi.h). Without it (S60 3rd
// Edition phones) videos keep a film tile.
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
class CThumbs;
class CTnmBridge;

struct TThumbJob { gl::u64 iKey; TInt iItem; TBool iBg; };   // iBg: background walk, not on screen

// one decode in flight
class CThumbSlot : public CActive
    {
public:
    CThumbSlot(CThumbs& aOwner);
    ~CThumbSlot();
    void Kick();                             // run the owner's StartNextL from RunL
    void StartConvert();                     // iDec into iBmp
    void Cleanup();
    TBool Busy() const { return IsActive() || iDec != NULL; }
    CImageDecoder* iDec;
    HBufC8* iData;                           // EXIF preview bytes (decoder reads them)
    CFbsBitmap* iBmp;
    TThumbJob iJob;
    TInt iOrient;
    TBool iFromPreview;
    TInt64 iStartUs;
private:
    void RunL();
    void DoCancel();
    TInt RunError(TInt aErr);
    CThumbs& iOwner;
    };

class CThumbs : public CBase
    {
    friend class CThumbSlot;
    friend class CTnmBridge;
public:
    static CThumbs* NewL(CGallery& aGal, MThumbObserver& aObs);
    ~CThumbs();
    void SetCellSize(TInt aSide);           // drops the memory level when it changes
    TInt CellSize() const { return iSide; }
    // a frame starts: how many disk reads it may do (few while scrolling fast)
    void BeginFrame(TBool aMoving);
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
    void Kick();                             // wake every idle slot
    TBool StartNextL(CThumbSlot& aSlot);     // EFalse: nothing to do now
    TBool NextJob(TThumbJob& aJob);          // from the queue, or the background walk
    void SlotDone(CThumbSlot& aSlot, TInt aErr);
    void FinishL(CThumbSlot& aSlot);
    void Fail(const TThumbJob& aJob);
    TBool InFlight(gl::u64 aKey) const;
    TBool TnmRequest(const TDesC& aPath, TBool aVideo, const TThumbJob& aJob);
    void TnmDone(const TThumbJob& aJob, TInt aErr, CFbsBitmap* aBmp);
    void StoreL(const TThumbJob& aJob, CFbsBitmap& aSrc);
    void StoreAnyL(const TThumbJob& aJob, CFbsBitmap& aBmp);
    static TInt WalkCb(TAny* aSelf);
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
    RArray<TThumbJob> iQueue;
    RArray<gl::u64> iFailed;
    // the decodes in flight
    enum { KSlots = 2 };
    CThumbSlot* iSlot[KSlots];
    // background walk over the library (items without a thumbnail yet)
    TInt iWalk;
    TBool iWalkDone;
    CPeriodic* iWalkTimer;
    TInt64 iMovedUs;                         // last frame that scrolled: no background work near it
    // the phone's Thumbnail Manager (NULL when the build or the phone has none)
    CTnmBridge* iTnm;
    TBool iTnmTried;
    gl::u16* i565;
    };
#endif
