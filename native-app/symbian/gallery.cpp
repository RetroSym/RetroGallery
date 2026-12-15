// gallery: see gallery.h
#include <bautils.h>
#include <utf.h>
#include "gallery.h"
#include "ui_log.h"

using namespace gl;

_LIT(KIndexFile, "library.idx");
_LIT(KFlagsFile, "flags.bin");
_LIT(KTrashFile, "trash.idx");
_LIT(KSettingsFile, "settings.txt");
_LIT(KAlbumsFile, "albums.txt");
_LIT(KEditsDir, "edits\\");
_LIT(KTrashSub, "\\Data\\RetroGallery\\Trash\\");
_LIT8(KFlagsMagic, "GFLG");

static TInt64 UtcOffsetUs()
    {
    return (TInt64)User::UTCOffset().Int() * 1000000;
    }

CGallery* CGallery::NewL(RFs& aFs)
    {
    CGallery* self = new (ELeave) CGallery(aFs);
    CleanupStack::PushL(self);
    self->ConstructL();
    CleanupStack::Pop(self);
    return self;
    }

CGallery::CGallery(RFs& aFs) : iFs(aFs)
    {
    clearRecipe(iClip);
    }

void CGallery::ConstructL()
    {
    iLib = new (ELeave) Library;
    iLib->setAlbumPrefs(&iPrefs);
    // data folder on the mass memory when there is one
    TDriveInfo di;
    if (iFs.Drive(di, EDriveE) == KErrNone && di.iType != EMediaNotPresent)
        iDataDir.Copy(_L("E:\\Data\\RetroGallery\\"));
    else
        iDataDir.Copy(_L("C:\\Data\\RetroGallery\\"));
    TInt err = iFs.MkDirAll(iDataDir);
    if (err != KErrNone && err != KErrAlreadyExists)
        {
        iDataDir.Copy(_L("C:\\Data\\RetroGallery\\"));
        iFs.MkDirAll(iDataDir);
        }
    TFileName ed(iDataDir);
    ed.Append(KEditsDir);
    iFs.MkDirAll(ed);
    iUtcOffsetUs = UtcOffsetUs();
    UiLog(_L("gallery: data folder %S"), &iDataDir);
    }

CGallery::~CGallery()
    {
    delete iScan;
    delete iQuick;
    iQDirs.ResetAndDestroy();
    iDirs.ResetAndDestroy();
    delete iNew;
    delete iLib;
    iFlags.Close();
    iSettings.Close();
    }

// ------------------------------------------------------------------ files
void CGallery::ReadFileL(const TDesC& aPath, Vec<u8>& aOut)
    {
    aOut.clear();
    RFile f;
    User::LeaveIfError(f.Open(iFs, aPath, EFileRead | EFileShareReadersOnly));
    CleanupClosePushL(f);
    TInt size = 0;
    User::LeaveIfError(f.Size(size));
    if (size > 64 * 1024 * 1024) User::Leave(KErrTooBig);
    if (!aOut.resize(size)) User::Leave(KErrNoMemory);
    TPtr8 p(aOut.data(), 0, size);
    User::LeaveIfError(f.Read(p, size));
    if (p.Length() != size) User::Leave(KErrCorrupt);
    CleanupStack::PopAndDestroy(&f);
    }

// writes "<path>.tmp" then replaces aPath: a crash never leaves half a file
TInt CGallery::WriteFile(const TDesC& aPath, const u8* aData, TInt aLen)
    {
    TFileName tmp(aPath);
    tmp.Append(_L(".tmp"));
    RFile f;
    TInt err = f.Replace(iFs, tmp, EFileWrite);
    if (err != KErrNone) return err;
    err = f.Write(TPtrC8(aData, aLen));
    if (err == KErrNone) err = f.Flush();
    f.Close();
    if (err != KErrNone) { iFs.Delete(tmp); return err; }
    iFs.Delete(aPath);
    return iFs.Rename(tmp, aPath);
    }

// ------------------------------------------------------------------ start
void CGallery::StartL()
    {
    LoadSettingsL();
    TRAPD(err, LoadPrefsL());
    iLib->applyPrefs();
    TRAP(err, LoadIndexL());
    if (err != KErrNone) UiLog(_L("gallery: no saved index (%d)"), err);
    TRAP(err, LoadFlagsL());
    TRAP(err, LoadTrashL());
    TRAP(err, PurgeExpiredL());
    Notify(EGalLibrary | EGalTrash);
    Rescan();
    }

void CGallery::LoadIndexL()
    {
    TFileName p(iDataDir);
    p.Append(KIndexFile);
    Vec<u8> b;
    ReadFileL(p, b);
    if (!iLib->load(b.data(), b.size())) User::Leave(KErrCorrupt);
    UiLog(_L("gallery: index %d items, %d albums"), iLib->count(), iLib->albumCount());
    }

void CGallery::SaveIndex()
    {
    Vec<u8> b;
    if (!iLib->save(b)) return;
    TFileName p(iDataDir);
    p.Append(KIndexFile);
    TInt err = WriteFile(p, b.data(), b.size());
    if (err != KErrNone) UiLog(_L("gallery: index not saved (%d)"), err);
    }

// flags.bin: "GFLG" u32 count, then count x (u64 path key, u8 flags)
void CGallery::LoadFlagsL()
    {
    TFileName p(iDataDir);
    p.Append(KFlagsFile);
    Vec<u8> b;
    ReadFileL(p, b);
    if (b.size() < 8 || TPtrC8(b.data(), 4) != KFlagsMagic) return;
    u32 n = rd32le(b.data() + 4);
    if ((u64)n * 9 + 8 > (u64)b.size()) return;
    iFlags.Reset();
    for (u32 i = 0; i < n; i++)
        {
        TFlagRec r;
        r.iKey = rd64le(b.data() + 8 + i * 9);
        r.iFlags = b[8 + i * 9 + 8];
        iFlags.Append(r);
        }
    // onto the library (the index may be older than the flags)
    for (TInt i = 0; i < iLib->count(); i++)
        {
        u64 k = iLib->pathKey(i);
        MediaItem& it = iLib->item(i);
        it.flags &= ~(kFlagFav | kFlagHidden);
        for (TInt j = 0; j < iFlags.Count(); j++)
            if (iFlags[j].iKey == k) { it.flags |= iFlags[j].iFlags & (kFlagFav | kFlagHidden); break; }
        }
    }

void CGallery::SaveFlags()
    {
    Vec<u8> b;
    TInt n = iFlags.Count();
    if (!b.resize(8 + n * 9)) return;
    Mem::Copy(b.data(), KFlagsMagic().Ptr(), 4);
    wr32le(b.data() + 4, n);
    for (TInt i = 0; i < n; i++)
        {
        wr64le(b.data() + 8 + i * 9, iFlags[i].iKey);
        b[8 + i * 9 + 8] = iFlags[i].iFlags;
        }
    TFileName p(iDataDir);
    p.Append(KFlagsFile);
    WriteFile(p, b.data(), b.size());
    }

void CGallery::SetFlag(const TInt* aItems, TInt aN, TUint8 aFlag, TBool aOn)
    {
    for (TInt i = 0; i < aN; i++)
        {
        TInt it = aItems[i];
        if (it < 0 || it >= iLib->count()) continue;
        MediaItem& m = iLib->item(it);
        if (aOn) m.flags |= aFlag; else m.flags &= ~aFlag;
        u64 k = iLib->pathKey(it);
        TInt j = 0;
        for (; j < iFlags.Count(); j++) if (iFlags[j].iKey == k) break;
        TUint8 f = m.flags & (kFlagFav | kFlagHidden);
        if (j < iFlags.Count())
            {
            if (f) iFlags[j].iFlags = f; else iFlags.Remove(j);
            }
        else if (f)
            {
            TFlagRec r;
            r.iKey = k;
            r.iFlags = f;
            iFlags.Append(r);
            }
        }
    SaveFlags();
    SaveIndex();
    Notify(EGalFlags);
    }

// ------------------------------------------------------------------ settings
void CGallery::LoadSettingsL()
    {
    iSettings.Reset();
    TFileName p(iDataDir);
    p.Append(KSettingsFile);
    Vec<u8> b;
    TRAPD(err, ReadFileL(p, b));
    if (err != KErrNone) return;
    TPtrC8 all(b.data(), b.size());
    while (all.Length())
        {
        TInt nl = all.Locate('\n');
        TPtrC8 line = nl < 0 ? all : all.Left(nl);
        all.Set(nl < 0 ? TPtrC8() : all.Mid(nl + 1));
        TInt eq = line.Locate('=');
        if (eq <= 0 || eq > 24) continue;
        TSetting s;
        s.iKey.Copy(line.Left(eq));
        TLex8 lex(line.Mid(eq + 1));
        if (lex.Val(s.iValue) != KErrNone) continue;
        iSettings.Append(s);
        }
    }

void CGallery::SaveSettings()
    {
    TBuf8<1024> out;
    for (TInt i = 0; i < iSettings.Count() && out.Length() < 980; i++)
        {
        out.Append(iSettings[i].iKey);
        out.AppendFormat(_L8("=%d\n"), iSettings[i].iValue);
        }
    TFileName p(iDataDir);
    p.Append(KSettingsFile);
    WriteFile(p, out.Ptr(), out.Length());
    }

TInt CGallery::Setting(const TDesC8& aKey, TInt aDefault) const
    {
    for (TInt i = 0; i < iSettings.Count(); i++) if (iSettings[i].iKey == aKey) return iSettings[i].iValue;
    return aDefault;
    }

void CGallery::SetSetting(const TDesC8& aKey, TInt aValue)
    {
    for (TInt i = 0; i < iSettings.Count(); i++)
        if (iSettings[i].iKey == aKey) { iSettings[i].iValue = aValue; SaveSettings(); return; }
    TSetting s;
    s.iKey.Copy(aKey.Left(24));
    s.iValue = aValue;
    iSettings.Append(s);
    SaveSettings();
    }

// ------------------------------------------------------------------ paths
void CGallery::PathOf(TInt aItem, TDes& aOut) const
    {
    aOut.Zero();
    if (aItem < 0 || aItem >= iLib->count()) return;
    TInt n = iLib->path(aItem, (wch*)aOut.Ptr(), aOut.MaxLength());
    aOut.SetLength(n > 0 ? n : 0);
    }

TInt CGallery::Find(const TDesC& aPath) const
    {
    TInt slash = aPath.LocateReverse('\\');
    if (slash < 0) return -1;
    return iLib->find(WPtr(aPath), slash + 1, WPtr(aPath) + slash + 1, aPath.Length() - slash - 1);
    }

// ------------------------------------------------------------------ album prefs
void CGallery::LoadPrefsL()
    {
    TFileName p(iDataDir);
    p.Append(KAlbumsFile);
    Vec<u8> b;
    ReadFileL(p, b);
    iPrefs.load(b.data(), b.size());
    }

void CGallery::SavePrefs()
    {
    Vec<u8> b;
    if (!iPrefs.save(b)) return;
    TFileName p(iDataDir);
    p.Append(KAlbumsFile);
    WriteFile(p, b.data(), b.size());
    }

void CGallery::PrefsChanged()
    {
    iLib->applyPrefs();
    if (iNew) iNew->applyPrefs();
    SavePrefs();
    Notify(EGalLibrary);
    }

// ------------------------------------------------------------------ scanning
void CGallery::Rescan()
    {
    QuickStart();
    if (iScan) return;
    delete iNew;
    iNew = NULL;
    iDirs.ResetAndDestroy();
    iNew = new Library;
    if (!iNew) return;
    iNew->setAlbumPrefs(&iPrefs);
    iFound = 0;
    iUtcOffsetUs = UtcOffsetUs();
    // roots: C:\Data\ and every other local drive's root (not Z:, ROM, RAM)
    TDriveList drives;
    if (iFs.DriveList(drives) != KErrNone) return;
    for (TInt d = EDriveC; d <= EDriveY; d++)
        {
        if (!drives[d]) continue;
        TDriveInfo di;
        if (iFs.Drive(di, d) != KErrNone || di.iType == EMediaNotPresent || di.iType == EMediaRom
            || di.iType == EMediaRam || di.iType == EMediaUnknown)
            continue;
        TChar ch;
        if (RFs::DriveToChar(d, ch) != KErrNone) continue;
        TBuf<16> root;
        root.Append(ch);
        root.Append(d == EDriveC ? _L(":\\Data\\") : _L(":\\"));
        HBufC* h = root.Alloc();
        if (h && iDirs.Append(h) != KErrNone) delete h;
        }
    iScan = CIdle::New(CActive::EPriorityIdle);
    if (!iScan) return;
    iScan->Start(TCallBack(ScanCb, this));
    UiLog(_L("gallery: scan started, %d roots"), iDirs.Count());
    Notify(EGalScan);
    }

TInt CGallery::ScanCb(TAny* aSelf)
    {
    CGallery* g = static_cast<CGallery*>(aSelf);
    if (g->ScanStep()) return 1;
    g->ScanDone();
    return 0;
    }

// one folder per step (a folder of 2000 photos is one GetDir: a few ms on the 808)
TBool CGallery::ScanStep()
    {
    TInt64 t0 = UiNowUs();
    while (iDirs.Count() > 0)
        {
        HBufC* dir = iDirs[iDirs.Count() - 1];
        iDirs.Remove(iDirs.Count() - 1);
        TInt64 d0 = UiNowUs();
        TRAPD(err, iFound += ScanDirL(*dir, *iNew, iDirs, EFalse));
        if (UiNowUs() - d0 > 300000) UiLog(_L("gallery: slow dir %d ms %S"), (TInt)((UiNowUs() - d0) / 1000), dir);
        if (err != KErrNone) UiLog(_L("gallery: scan %S failed %d"), dir, err);
        delete dir;
        if (UiNowUs() - t0 > 8000) break;          // stay out of the way of drawing
        }
    return iDirs.Count() > 0;
    }

TBool CGallery::SkipDir(const TDesC& aParent, const TDesC& aName) const
    {
    if (aName.Length() == 0 || aName[0] == '.' || aName[0] == '_') return ETrue;   // _PAlbTN etc.
    TBool root = aParent.Length() == 3;            // "E:\"
    if (root)
        {
        _LIT(KPrivate, "Private"); _LIT(KSys, "Sys"); _LIT(KResource, "Resource");
        _LIT(KSystem, "System"); _LIT(KSounds, "Sounds");
        if (!aName.CompareF(KPrivate) || !aName.CompareF(KSys) || !aName.CompareF(KResource)
            || !aName.CompareF(KSystem) || !aName.CompareF(KSounds))
            return ETrue;
        }
    // our own folder (trash, edits) and other apps' caches
    _LIT(KRetro, "RetroGallery");
    _LIT(KCache, "Cache");
    _LIT(KThumb, "Thumbnails");
    if (!aName.CompareF(KRetro) || !aName.CompareF(KCache) || !aName.CompareF(KThumb)) return ETrue;
    return EFalse;
    }

TInt CGallery::ScanDirL(const TDesC& aDir, Library& aLib, RPointerArray<HBufC>& aSubs, TBool aQuick)
    {
    TInt added = 0;
    TFileName pattern(aDir);
    pattern.Append('*');
    CDir* list = NULL;
    User::LeaveIfError(iFs.GetDir(pattern, KEntryAttNormal | KEntryAttDir | KEntryAttHidden, ESortNone, list));
    CleanupStack::PushL(list);
    TInt folder = -1;
    for (TInt i = 0; i < list->Count(); i++)
        {
        const TEntry& e = (*list)[i];
        if (e.IsDir())
            {
            if (SkipDir(aDir, e.iName) || aDir.Length() + e.iName.Length() + 2 > KMaxFileName) continue;
            if (aQuick)
                {
                TInt bs = 0;
                for (TInt k = 0; k < aDir.Length(); k++) if (aDir[k] == '\\') bs++;
                if (bs >= 5) continue;                  // dated camera folders are 4 deep
                }
            HBufC* sub = HBufC::NewL(aDir.Length() + e.iName.Length() + 1);
            sub->Des().Copy(aDir);
            sub->Des().Append(e.iName);
            sub->Des().Append('\\');
            if (aSubs.Append(sub) != KErrNone) delete sub;
            continue;
            }
        TInt kind = kindFromName(WPtr(e.iName), e.iName.Length());
        if (kind < 0 || e.iSize <= 0) continue;
        if (aQuick && aLib.find(WPtr(aDir), aDir.Length(), WPtr(e.iName), e.iName.Length()) >= 0) continue;
        if (folder < 0) folder = aLib.addFolder(WPtr(aDir), aDir.Length());
        MediaItem m;
        Mem::FillZ(&m, sizeof(m));
        TTime local = e.iModified + TTimeIntervalMicroSeconds(iUtcOffsetUs);
        m.time = local.Int64();
        TDateTime dt = local.DateTime();
        m.year = (u16)dt.Year();
        m.month = (u8)(dt.Month() + 1);
        m.day = (u8)(dt.Day() + 1);
        m.size = (u32)e.iSize;
        m.folder = folder;
        m.kind = (u8)kind;
        aLib.addItem(m, WPtr(e.iName), e.iName.Length());
        added++;
        }
    CleanupStack::PopAndDestroy(list);
    return added;
    }

// ------------------------------------------------------------------ quick pass
// The full scan walks every folder of every drive at idle priority, so a photo just
// taken could take a while to show. This pass looks only at the folders already known
// plus the camera / image roots (a few ms each) and adds what is new at once.
void CGallery::QuickStart()
    {
    if (iQuick) return;
    iQDirs.ResetAndDestroy();
    iQAdded = 0;
    iLib->index();
    for (TInt f = 0; f < iLib->folders(); f++)
        {
        const wch* p = iLib->folderPath(f);
        TPtrC dp((const TUint16*)p, wlen(p));
        HBufC* h = dp.Alloc();
        if (h && iQDirs.Append(h) != KErrNone) delete h;
        }
    TDriveList drives;
    if (iFs.DriveList(drives) == KErrNone)
        for (TInt d = EDriveC; d <= EDriveY; d++)
            {
            if (!drives[d]) continue;
            TDriveInfo di;
            if (iFs.Drive(di, d) != KErrNone || di.iType == EMediaNotPresent || di.iType == EMediaRom
                || di.iType == EMediaRam || di.iType == EMediaUnknown) continue;
            TChar ch;
            if (RFs::DriveToChar(d, ch) != KErrNone) continue;
            static const TText* const KRoots[] = { _S(":\\DCIM\\"), _S(":\\Images\\"), _S(":\\Videos\\"),
                _S(":\\Data\\Images\\"), _S(":\\Data\\Videos\\"), NULL };
            for (TInt r = 0; KRoots[r]; r++)
                {
                TBuf<40> root;
                root.Append(ch);
                root.Append(TPtrC(KRoots[r]));
                HBufC* h = root.Alloc();
                if (h && iQDirs.Append(h) != KErrNone) delete h;
                }
            }
    iQuick = CIdle::New(CActive::EPriorityStandard);
    if (iQuick) iQuick->Start(TCallBack(QuickCb, this));
    }

TInt CGallery::QuickCb(TAny* aSelf)
    {
    CGallery* g = static_cast<CGallery*>(aSelf);
    if (g->QuickStep()) return 1;
    g->QuickDone();
    return 0;
    }

TBool CGallery::QuickStep()
    {
    TInt64 t0 = UiNowUs();
    while (iQDirs.Count() > 0)
        {
        HBufC* dir = iQDirs[iQDirs.Count() - 1];
        iQDirs.Remove(iQDirs.Count() - 1);
        TInt n = 0;
        TRAPD(err, n = ScanDirL(*dir, *iLib, iQDirs, ETrue));
        if (err == KErrNone) iQAdded += n;
        delete dir;
        if (UiNowUs() - t0 > 15000) break;
        }
    return iQDirs.Count() > 0;
    }

void CGallery::QuickDone()
    {
    delete iQuick;
    iQuick = NULL;
    if (!iQAdded) return;
    UiLog(_L("gallery: quick pass found %d new"), iQAdded);
    iLib->sort();
    SaveIndex();
    Notify(EGalLibrary);
    }

void CGallery::ScanDone()
    {
    delete iScan;
    iScan = NULL;
    iNew->carryFrom(*iLib);
    iNew->sort();
    // favourites / hidden by path (survive a lost index)
    for (TInt i = 0; i < iNew->count() && iFlags.Count(); i++)
        {
        u64 k = iNew->pathKey(i);
        for (TInt j = 0; j < iFlags.Count(); j++)
            if (iFlags[j].iKey == k) { iNew->item(i).flags |= iFlags[j].iFlags & (kFlagFav | kFlagHidden); break; }
        }
    // nothing changed: keep the library as it is, so open screens and the decoded
    // photo in the viewer are not thrown away
    if (iNew->count() == iLib->count())
        {
        TBool same = ETrue;
        for (TInt i = 0; i < iNew->count() && same; i++)
            same = iNew->key(i) == iLib->key(i) && iNew->item(i).flags == iLib->item(i).flags;
        if (same)
            {
            delete iNew;
            iNew = NULL;
            UiLog(_L("gallery: scan done, unchanged"));
            Notify(EGalScan);
            return;
            }
        }
    Library* old = iLib;
    iLib = iNew;
    iNew = NULL;
    delete old;
    UiLog(_L("gallery: scan done, %d items, %d albums"), iLib->count(), iLib->albumCount());
    SaveIndex();
    Notify(EGalLibrary | EGalScan);
    }

void CGallery::AddFileL(const TDesC& aPath)
    {
    TEntry e;
    User::LeaveIfError(iFs.Entry(aPath, e));
    TInt slash = aPath.LocateReverse('\\');
    TPtrC dir = aPath.Left(slash + 1);
    TPtrC name = aPath.Mid(slash + 1);
    TInt kind = kindFromName(WPtr(name), name.Length());
    if (kind < 0) return;
    MediaItem m;
    Mem::FillZ(&m, sizeof(m));
    TTime local = e.iModified + TTimeIntervalMicroSeconds(UtcOffsetUs());
    m.time = local.Int64();
    TDateTime dt = local.DateTime();
    m.year = (u16)dt.Year();
    m.month = (u8)(dt.Month() + 1);
    m.day = (u8)(dt.Day() + 1);
    m.size = (u32)e.iSize;
    m.folder = iLib->addFolder(WPtr(dir), dir.Length());
    m.kind = (u8)kind;
    iLib->addItem(m, WPtr(name), name.Length());
    iLib->sort();
    SaveIndex();
    Notify(EGalLibrary);
    }

// ------------------------------------------------------------------ trash
static void ToUtf8(const TDesC& aIn, char* aOut, TInt aMax)
    {
    TPtr8 p((TUint8*)aOut, 0, aMax - 1);
    CnvUtfConverter::ConvertFromUnicodeToUtf8(p, aIn);
    aOut[p.Length()] = 0;
    }

static void FromUtf8(const char* aIn, TDes& aOut)
    {
    TPtrC8 p((const TUint8*)aIn, User::StringLength((const TUint8*)aIn));
    if (CnvUtfConverter::ConvertToUnicodeFromUtf8(aOut, p) < 0) aOut.Copy(p);
    }

void CGallery::TrashPath(TInt aEntry, TDes& aOut) const
    {
    const TrashEntry& e = iTrash.at(aEntry);
    aOut.Zero();
    aOut.Append(TChar(e.original[0]));
    aOut.Append(':');
    aOut.Append(KTrashSub);
    TBuf<64> s;
    FromUtf8(e.stored, s);
    aOut.Append(s);
    }

void CGallery::LoadTrashL()
    {
    TFileName p(iDataDir);
    p.Append(KTrashFile);
    Vec<u8> b;
    ReadFileL(p, b);
    if (!iTrash.load(b.data(), b.size())) UiLog(_L("gallery: trash index unreadable"));
    }

void CGallery::SaveTrash()
    {
    Vec<u8> b;
    TInt n = iTrash.save(b);
    if (n <= 0) return;
    TFileName p(iDataDir);
    p.Append(KTrashFile);
    WriteFile(p, b.data(), n);
    }

TInt CGallery::DeleteL(const TInt* aItems, TInt aN)
    {
    RArray<TInt> gone;
    CleanupClosePushL(gone);
    TTime now;
    now.UniversalTime();
    TInt64 secs = now.Int64() / 1000000;
    for (TInt i = 0; i < aN; i++)
        {
        TInt it = aItems[i];
        TFileName src;
        PathOf(it, src);
        if (src.Length() < 3) continue;
        TFileName dir;
        dir.Append(src[0]);
        dir.Append(':');
        dir.Append(KTrashSub);
        iFs.MkDirAll(dir);
        char orig[kTrashPathMax];
        ToUtf8(src, orig, sizeof(orig));
        char stored[64];
        iTrash.storedName(orig, stored);
        TBuf<64> s;
        FromUtf8(stored, s);
        TFileName dst(dir);
        dst.Append(s);
        TInt err = iFs.Rename(src, dst);
        if (err != KErrNone)
            {
            UiLog(_L("gallery: delete %S failed %d"), &src, err);
            continue;
            }
        iTrash.add(orig, stored, secs, iLib->item(it).size);
        // the recipe of an edited copy goes with it
        gone.AppendL(it);
        }
    if (gone.Count())
        {
        // removeItems wants the indices in the current order
        for (TInt a = 0; a < gone.Count(); a++)
            for (TInt b = a + 1; b < gone.Count(); b++)
                if (gone[b] < gone[a]) { TInt t = gone[a]; gone[a] = gone[b]; gone[b] = t; }
        iLib->removeItems(&gone[0], gone.Count());
        SaveIndex();
        SaveTrash();
        Notify(EGalLibrary | EGalTrash);
        }
    TInt n = gone.Count();
    CleanupStack::PopAndDestroy(&gone);
    return n;
    }

TInt CGallery::RestoreL(const TInt* aEntries, TInt aN)
    {
    // highest index first so the rest stay valid
    RArray<TInt> idx;
    CleanupClosePushL(idx);
    for (TInt i = 0; i < aN; i++) idx.AppendL(aEntries[i]);
    for (TInt a = 0; a < idx.Count(); a++)
        for (TInt b = a + 1; b < idx.Count(); b++)
            if (idx[b] > idx[a]) { TInt t = idx[a]; idx[a] = idx[b]; idx[b] = t; }
    TInt done = 0;
    for (TInt i = 0; i < idx.Count(); i++)
        {
        TInt e = idx[i];
        if (e < 0 || e >= iTrash.count()) continue;
        TFileName src, dst;
        TrashPath(e, src);
        FromUtf8(iTrash.at(e).original, dst);
        TInt slash = dst.LocateReverse('\\');
        if (slash > 0) iFs.MkDirAll(dst.Left(slash + 1));
        // a new file took the name meanwhile: "name (2).jpg"
        TEntry ent;
        for (TInt k = 2; k < 100 && iFs.Entry(dst, ent) == KErrNone; k++)
            {
            TFileName o;
            FromUtf8(iTrash.at(e).original, o);
            TInt dot = o.LocateReverse('.');
            if (dot < slash) dot = o.Length();
            dst.Copy(o.Left(dot));
            dst.AppendFormat(_L(" (%d)"), k);
            dst.Append(o.Mid(dot));
            }
        TInt err = iFs.Rename(src, dst);
        if (err != KErrNone) { UiLog(_L("gallery: restore failed %d"), err); continue; }
        iTrash.remove(e);
        TRAP_IGNORE(AddFileL(dst));
        done++;
        }
    CleanupStack::PopAndDestroy(&idx);
    SaveTrash();
    Notify(EGalTrash | EGalLibrary);
    return done;
    }

TInt CGallery::PurgeL(const TInt* aEntries, TInt aN)
    {
    RArray<TInt> idx;
    CleanupClosePushL(idx);
    for (TInt i = 0; i < aN; i++) idx.AppendL(aEntries[i]);
    for (TInt a = 0; a < idx.Count(); a++)
        for (TInt b = a + 1; b < idx.Count(); b++)
            if (idx[b] > idx[a]) { TInt t = idx[a]; idx[a] = idx[b]; idx[b] = t; }
    TInt done = 0;
    for (TInt i = 0; i < idx.Count(); i++)
        {
        TInt e = idx[i];
        if (e < 0 || e >= iTrash.count()) continue;
        TFileName p;
        TrashPath(e, p);
        TInt err = iFs.Delete(p);
        if (err != KErrNone && err != KErrNotFound && err != KErrPathNotFound) continue;
        iTrash.remove(e);
        done++;
        }
    CleanupStack::PopAndDestroy(&idx);
    SaveTrash();
    Notify(EGalTrash);
    return done;
    }

void CGallery::PurgeExpiredL()
    {
    TTime now;
    now.UniversalTime();
    Vec<int> ex;
    iTrash.expired(now.Int64() / 1000000, ex);
    if (ex.size()) PurgeL(ex.data(), ex.size());
    // files whose trash copy vanished (card swapped) drop out of the list too
    for (TInt i = iTrash.count() - 1; i >= 0; i--)
        {
        TFileName p;
        TrashPath(i, p);
        TEntry e;
        TInt err = iFs.Entry(p, e);
        if (err == KErrNotFound || err == KErrPathNotFound) iTrash.remove(i);
        }
    }

// ------------------------------------------------------------------ rename
TInt CGallery::Rename(TInt aItem, const TDesC& aNewName)
    {
    TFileName src;
    PathOf(aItem, src);
    TInt slash = src.LocateReverse('\\');
    if (slash < 0) return KErrNotFound;
    TBuf<128> name(aNewName.Left(120));
    name.Trim();
    if (!name.Length() || name.Locate('\\') >= 0 || name.Locate('/') >= 0 || name.Locate(':') >= 0
        || name.Locate('*') >= 0 || name.Locate('?') >= 0 || name.Locate('"') >= 0
        || name.Locate('<') >= 0 || name.Locate('>') >= 0 || name.Locate('|') >= 0)
        return KErrBadName;
    // keep the extension when the new name has none
    TInt dot = src.LocateReverse('.');
    if (name.LocateReverse('.') < 0 && dot > slash) name.Append(src.Mid(dot).Left(name.MaxLength() - name.Length()));
    TFileName dst(src.Left(slash + 1));
    dst.Append(name);
    if (dst.CompareF(src) == 0) return KErrNone;
    TInt err = iFs.Rename(src, dst);
    if (err != KErrNone) return err;
    // carry the flags to the new path
    TUint8 f = iLib->item(aItem).flags & (kFlagFav | kFlagHidden);
    TInt one[1] = { aItem };
    iLib->removeItems(one, 1);
    TRAP(err, AddFileL(dst));
    if (f)
        {
        TInt n = Find(dst);
        if (n >= 0)
            {
            if (f & kFlagFav) SetFlag(&n, 1, kFlagFav, ETrue);
            if (f & kFlagHidden) SetFlag(&n, 1, kFlagHidden, ETrue);
            }
        }
    return KErrNone;
    }

// ------------------------------------------------------------------ editor
void CGallery::RecipePath(u64 aKey, TDes& aOut) const
    {
    aOut.Copy(iDataDir);
    aOut.Append(KEditsDir);
    aOut.AppendNumFixedWidth((TUint)(aKey >> 32), EHex, 8);
    aOut.AppendNumFixedWidth((TUint)aKey, EHex, 8);
    aOut.Append(_L(".gedt"));
    }

TBool CGallery::LoadRecipe(TInt aItem, EditRecipe& aOut)
    {
    clearRecipe(aOut);
    TFileName p;
    RecipePath(iLib->pathKey(aItem), p);
    Vec<u8> b;
    TRAPD(err, ReadFileL(p, b));
    if (err != KErrNone) return EFalse;
    return loadRecipe(b.data(), b.size(), aOut);
    }

void CGallery::SaveRecipeL(const TDesC& aPath, const EditRecipe& aR)
    {
    TInt i = Find(aPath);
    if (i < 0) return;
    u8 buf[kRecipeMaxBytes];
    TInt n = saveRecipe(aR, buf);
    TFileName p;
    RecipePath(iLib->pathKey(i), p);
    User::LeaveIfError(WriteFile(p, buf, n));
    iLib->item(i).flags |= kFlagEdited;
    }

void CGallery::EditedName(const TDesC& aPath, TDes& aOut)
    {
    TInt slash = aPath.LocateReverse('\\');
    TInt dot = aPath.LocateReverse('.');
    if (dot < slash) dot = aPath.Length();
    TPtrC base = aPath.Left(dot);
    // an edited copy of an edited copy: "a_edited_2", not "a_edited_edited"
    _LIT(KEd, "_edited");
    TInt cut = base.Find(KEd);
    if (cut > slash) base.Set(base.Left(cut));
    for (TInt k = 1; k < 1000; k++)
        {
        aOut.Copy(base);
        aOut.Append(KEd);
        if (k > 1) aOut.AppendFormat(_L("_%d"), k);
        aOut.Append(_L(".jpg"));
        TEntry e;
        if (iFs.Entry(aOut, e) != KErrNone) return;
        }
    }
