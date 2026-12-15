// gallery: the model. Owns the Library (core/media), finds photos and videos on the
// drives in small CIdle steps (the saved index shows the grid at once, the rescan
// then brings it up to date), keeps favourites / hidden flags, Recently Deleted
// (core/trash) and the editor's saved recipes. Everything runs on the UI thread in
// short steps, so the UI never waits on it.
#ifndef RG_GALLERY_H
#define RG_GALLERY_H
#include <e32base.h>
#include <f32file.h>
#include "../core/media.h"
#include "../core/trash.h"
#include "../core/imgops.h"

enum TGalChange
    {
    EGalLibrary = 1,      // items added / removed / reordered: view lists must be rebuilt
    EGalFlags = 2,        // favourite / hidden changed
    EGalTrash = 4,        // Recently Deleted changed
    EGalScan = 8          // scanning started / stopped (progress text)
    };

class MGalleryObserver
    {
public:
    virtual void GalleryChanged(TInt aWhat) = 0;
    };

class CGallery : public CBase
    {
public:
    static CGallery* NewL(RFs& aFs);
    ~CGallery();
    void SetObserver(MGalleryObserver* aObs) { iObs = aObs; }
    void StartL();                          // load the index, then rescan in the background
    void Rescan();                          // e.g. back in the foreground
    TBool Scanning() const { return iScan != NULL; }
    TInt ScanFound() const { return iFound; }

    gl::Library& Lib() { return *iLib; }
    RFs& Fs() { return iFs; }
    // full path of an item
    void PathOf(TInt aItem, TDes& aOut) const;
    TInt Find(const TDesC& aPath) const;    // -1 = not in the library

    // ---- flags
    void SetFlag(const TInt* aItems, TInt aN, TUint8 aFlag, TBool aOn);
    TBool HasFlag(TInt aItem, TUint8 aFlag) const { return (iLib->item(aItem).flags & aFlag) != 0; }

    // ---- delete / Recently Deleted
    // moves the files into the trash folder of their drive; returns how many moved
    TInt DeleteL(const TInt* aItems, TInt aN);
    gl::Trash& Trash() { return iTrash; }
    void TrashPath(TInt aEntry, TDes& aOut) const;
    TInt RestoreL(const TInt* aEntries, TInt aN);      // back to where they were
    TInt PurgeL(const TInt* aEntries, TInt aN);        // deleted for good
    void PurgeExpiredL();

    // ---- rename (same folder); KErrAlreadyExists, KErrBadName, ...
    TInt Rename(TInt aItem, const TDesC& aNewName);

    // ---- editor
    TBool LoadRecipe(TInt aItem, gl::EditRecipe& aOut);
    void SaveRecipeL(const TDesC& aPath, const gl::EditRecipe& aRecipe);
    // a free name beside aPath: "name_edited.jpg", "name_edited_2.jpg", ...
    void EditedName(const TDesC& aPath, TDes& aOut);
    // a file written by the app (edited copy): add it now, no rescan needed
    void AddFileL(const TDesC& aPath);
    // tell the screens that the library changed (after AddFileL)
    void Announce(TInt aWhat) { Notify(aWhat); }
    // copy / paste edits
    void SetClipboard(const gl::EditRecipe& aR) { iClip = aR; iHasClip = ETrue; }
    TBool Clipboard(gl::EditRecipe& aOut) const { if (iHasClip) aOut = iClip; return iHasClip; }

    // app data folder "X:\Data\RetroGallery\" (memory card when there is one)
    const TDesC& DataDir() const { return iDataDir; }
    // settings (small key=value file)
    TInt Setting(const TDesC8& aKey, TInt aDefault) const;
    void SetSetting(const TDesC8& aKey, TInt aValue);
    // which albums show (Settings > Albums): change Prefs(), then call PrefsChanged()
    gl::AlbumPrefs& Prefs() { return iPrefs; }
    void PrefsChanged();                    // applies, saves, tells the screens

private:
    CGallery(RFs& aFs);
    void ConstructL();
    void Notify(TInt aWhat) { if (iObs) iObs->GalleryChanged(aWhat); }
    // index file
    void LoadIndexL();
    void SaveIndex();
    void LoadFlagsL();
    void SaveFlags();
    void LoadTrashL();
    void SaveTrash();
    void LoadSettingsL();
    void SaveSettings();
    void LoadPrefsL();
    void SavePrefs();
    // scanning
    static TInt ScanCb(TAny* aSelf);
    TBool ScanStep();                       // ETrue = more to do
    TInt ScanDirL(const TDesC& aDir, gl::Library& aLib, RPointerArray<HBufC>& aSubs, TBool aQuick);
    // quick pass: camera folders and known folders only, so new photos show at once
    void QuickStart();
    static TInt QuickCb(TAny* aSelf);
    TBool QuickStep();
    void QuickDone();
    void ScanDone();
    TBool SkipDir(const TDesC& aParent, const TDesC& aName) const;
    void ReadFileL(const TDesC& aPath, gl::Vec<gl::u8>& aOut);
    TInt WriteFile(const TDesC& aPath, const gl::u8* aData, TInt aLen);
    void RecipePath(gl::u64 aKey, TDes& aOut) const;

    RFs& iFs;
    MGalleryObserver* iObs;
    gl::Library* iLib;
    gl::Library* iNew;                      // being scanned
    CIdle* iScan;
    CIdle* iQuick;
    RPointerArray<HBufC> iQDirs;
    TInt iQAdded;
    RPointerArray<HBufC> iDirs;             // still to visit
    TInt iFound;
    TInt64 iUtcOffsetUs;
    TBuf<40> iDataDir;
    gl::Trash iTrash;
    gl::EditRecipe iClip;
    TBool iHasClip;
    // favourites / hidden by path key (kept when the index is rebuilt or lost)
    struct TFlagRec { gl::u64 iKey; TUint8 iFlags; };
    RArray<TFlagRec> iFlags;
    struct TSetting { TBuf8<24> iKey; TInt iValue; };
    RArray<TSetting> iSettings;
    gl::AlbumPrefs iPrefs;
    };

// UTF-16 path helpers between Symbian descriptors and core strings
inline const gl::wch* WPtr(const TDesC& aD) { return (const gl::wch*)aD.Ptr(); }
#endif
