// tnmapi: the parts of the phone's Thumbnail Manager (thumbnailmanager.dll, Symbian^3 and
// Belle) that RetroGallery calls, declared here because the S60 3.2 SDK and the Belle SDK
// that this app builds with have no files for it. Nothing is linked: thumbs.cpp loads the
// DLL with RLibrary and looks up NewL by its frozen export number, so the app still starts
// on a phone without it.
//
// The order of the virtual functions is the binary layout of the real classes, taken from
// the Symbian Foundation's open source (imagehandling_plat/thumbnailmanager_api, EPL 1.0).
// Functions are only ever added at the end there, so the first ones keep their places.
// Only call what is declared; never add, remove or reorder a line above the last one used.
#ifndef RG_TNMAPI_H
#define RG_TNMAPI_H
#include <e32base.h>
#include <gdi.h>

class CFbsBitmap;
class CDesC16Array;

namespace rgtnm
{
typedef TInt TRequestId;
typedef TUint32 TItemId;

// TThumbnailSize
enum TSizeKind
    {
    EUnknownSize, ECustomSize,
    EImageGrid, EImageList, EImageFullScreen,
    EVideoGrid, EVideoList, EVideoFullScreen,
    EAudioGrid, EAudioList, EAudioFullScreen,
    EGrid, EList, EFullScreen               // the right one for the file's type
    };

// MThumbnailData
class MData
    {
public:
    virtual CFbsBitmap* Bitmap() = 0;
    virtual CFbsBitmap* DetachBitmap() = 0;
    virtual TAny* ClientData() = 0;
    };

// MThumbnailManagerObserver (implemented by RetroGallery)
class MObserver
    {
public:
    virtual void ThumbnailPreviewReady(MData& aThumbnail, TRequestId aId) = 0;
    virtual void ThumbnailReady(TInt aError, MData& aThumbnail, TRequestId aId) = 0;
    };

// CThumbnailObjectSource: made by the DLL, deleted through CBase's virtual destructor
class CSource : public CBase
    {
    };

// CThumbnailManager
class CManager : public CBase
    {
public:
    enum TFlags { EDefaultFlags = 0, EAllowAnySize = 1, EDoNotCreate = 2, ECropToAspectRatio = 4 };
    enum TQuality { EOptimizeForQuality, EOptimizeForPerformance, EOptimizeForQualityWithPreview };
    virtual ~CManager() {}
    virtual TDisplayMode DisplayMode() const = 0;
    virtual void SetDisplayModeL(TDisplayMode aDisplayMode) = 0;
    virtual TQuality QualityPreference() const = 0;
    virtual void SetQualityPreferenceL(TQuality aQuality) = 0;
    virtual const TSize& ThumbnailSize() const = 0;
    virtual void SetThumbnailSizeL(const TSize& aSize) = 0;
    virtual TFlags Flags() const = 0;
    virtual void SetFlagsL(TFlags aFlags) = 0;
    virtual TRequestId GetThumbnailL(CSource& aSource, TAny* aClientData, TInt aPriority) = 0;
    virtual void DeleteThumbnails(CSource& aSource) = 0;
    virtual TRequestId CreateThumbnails(CSource& aSource, TInt aPriority) = 0;
    virtual TInt CancelRequest(TRequestId aId) = 0;
    virtual TInt ChangePriority(TRequestId aId, TInt aNewPriority) = 0;
    virtual const CDesC16Array& GetSupportedMimeTypesL() = 0;
    virtual void DeleteThumbnails(const TItemId aItemId) = 0;
    virtual void SetThumbnailSizeL(const TSizeKind aKind) = 0;      // last one used
    };

// exports of thumbnailmanager.dll (eabi/thumbnailmanageru.def, frozen)
const TInt KOrdManagerNewL = 1;   // CThumbnailManager::NewL(MThumbnailManagerObserver&)
const TInt KOrdSourceNewL = 4;    // CThumbnailObjectSource::NewL(const TDesC& aUri, const TDesC& aMimeType)
typedef CManager* (*TManagerNewL)(MObserver& aObserver);
typedef CSource* (*TSourceNewL)(const TDesC& aUri, const TDesC& aMimeType);
}
#endif
