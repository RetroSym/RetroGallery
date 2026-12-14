// scr_video: plays a library video in the player (CVideoScreen): laid out like the
// phone's Videos app, the video on top with its controls and the other videos below.
// MMF CVideoPlayerUtility uses the phone's own hardware decoders (MP4 / 3GP / MOV with
// H.264, MPEG-4 or H.263 up to 1080p), so playback stays smooth at every resolution
// the camera records. A file the phone has no decoder for shows a message.
#include "screens.h"
#include "ui_video.h"
#include "volkeys.h"
#include "ui_log.h"
#include "../core/media.h"

using namespace gl;

class CVideoHost : public CGalScreen, public MVideoScreenObserver
    {
public:
    CVideoHost(CGalView& aView) : CGalScreen(aView) {}
    ~CVideoHost();
    void ConstructL(TInt aItem);
    void Draw(TUiPainter& aP) { aP.Rect(0, 0, iView.W(), iView.H(), 0x000000); }
    void Touch(TInt, TInt, const TPoint&, TInt64) {}
    void Activated();
    void Deactivated();
    // MVideoScreenObserver
    void VideoBack() { Close(); }
    void VideoEnded() {}                 // stays on the last frame with the play button
    void VideoNext();                    // the next video in the library
    void VideoMenu();                    // share this video
    void VideoError(TInt aErr);
    void VideoStarted() { iKeys->Start(); }
    void VideoVolume(TInt aStep) { iView.Gal().SetSetting(_L8("volume"), aStep); }
    void VideoWindowEnded() {}
    void VideoSeek(TInt) {}
    void VideoPosition(TInt) {}
    // the list under the video: every video in the library, newest first
    TInt VideoCount() { return iVids.size(); }
    TInt VideoCurrent();
    void VideoRow(TInt aIndex, TDes& aName, TDes& aSub);
    CFbsBitmap* VideoThumb(TInt aIndex, TInt aSide);
    void VideoPick(TInt aIndex);
    void ThumbReady(gl::u64) { if (iVideo) iVideo->DrawDeferred(); }
    void GalleryChanged(TInt aWhat);
private:
    void Play(TInt aItem);
    void Close();
    static TInt CloseCb(TAny* aSelf);
    TInt iItem;
    gl::Vec<int> iVids;
    TFileName iPath;
    CVideoScreen* iVideo;
    CVolKeys* iKeys;
    CAsyncCallBack* iCloser;            // leave the screen after the player's own callback returns
    TBool iClosing;
    };

CGalScreen* NewVideoScreenL(CGalView& aView, TInt aItem)
    {
    CVideoHost* s = new (ELeave) CVideoHost(aView);
    CleanupStack::PushL(s);
    s->ConstructL(aItem);
    CleanupStack::Pop(s);
    return s;
    }

void CVideoHost::ConstructL(TInt aItem)
    {
    iItem = aItem;
    iView.Gal().PathOf(aItem, iPath);
    iView.Gal().Lib().listAll(iVids, kVideo);
    iCloser = new (ELeave) CAsyncCallBack(TCallBack(CloseCb, this), CActive::EPriorityStandard);
    iVideo = CVideoScreen::NewL(*this);
    iKeys = CVolKeys::NewL(*iVideo);
    }

CVideoHost::~CVideoHost()
    {
    delete iCloser;
    delete iKeys;
    if (iVideo) iVideo->Hide();
    delete iVideo;
    }

void CVideoHost::Activated()
    {
    Library& lib = iView.Gal().Lib();
    const MediaItem& m = lib.item(iItem);
    TBuf<128> title;
    title.Copy(TPtrC((const TText*)lib.name(iItem), wlen(lib.name(iItem))).Left(128));
    TBuf<64> sub;
    TTime t(m.time);
    TRAP_IGNORE(t.FormatL(sub, _L("%F%D %N %Y, %H:%T")));
    if (m.w && m.h)
        {
        sub.Append(_L(", "));
        sub.AppendNum(Min(m.w, m.h));
        sub.Append('p');
        }
    TRAPD(err, iVideo->ShowL(title, sub));
    if (err != KErrNone) { VideoError(err); return; }
    iVideo->SetQualityLabel(KNullDesC);
    iVideo->SetVolumeStep(iView.Gal().Setting(_L8("volume"), 6));
    iVideo->SetWindow(0, 0, ETrue, EFalse);
    TRAP(err, iVideo->OpenL(iPath, 0));
    if (err != KErrNone) VideoError(err);
    }

void CVideoHost::Deactivated()
    {
    if (iKeys) iKeys->Stop();
    if (iVideo) iVideo->Hide();
    }

void CVideoHost::Play(TInt aItem)
    {
    if (aItem < 0 || aItem == iItem) return;
    iVideo->CloseVideo();
    iItem = aItem;
    iView.Gal().PathOf(iItem, iPath);
    Activated();
    }

void CVideoHost::VideoNext()
    {
    TInt cur = VideoCurrent();
    if (cur < 0 || iVids.size() < 2) return;
    // the next one in the list (wraps round at the end)
    Play(iVids[cur + 1 < iVids.size() ? cur + 1 : 0]);
    }

TInt CVideoHost::VideoCurrent()
    {
    for (TInt i = 0; i < iVids.size(); i++) if (iVids[i] == iItem) return i;
    return -1;
    }

void CVideoHost::VideoRow(TInt aIndex, TDes& aName, TDes& aSub)
    {
    aName.Zero();
    aSub.Zero();
    if (aIndex < 0 || aIndex >= iVids.size()) return;
    Library& lib = iView.Gal().Lib();
    TInt it = iVids[aIndex];
    if (it < 0 || it >= lib.count()) return;
    const wch* n = lib.name(it);
    TPtrC name((const TText*)n, wlen(n));
    // the name without its extension, like the Videos app
    TInt dot = name.LocateReverse('.');
    aName.Copy((dot > 0 ? name.Left(dot) : name).Left(aName.MaxLength()));
    const MediaItem& m = lib.item(it);
    char buf[32];
    if (m.durMs)
        {
        formatDuration(m.durMs, buf, sizeof(buf));
        aSub.Copy(TPtrC8((const TUint8*)buf).Left(aSub.MaxLength() / 2));
        aSub.Append(_L(", "));
        }
    formatSize(m.size, buf, sizeof(buf));
    TBuf<32> sz;
    sz.Copy(TPtrC8((const TUint8*)buf).Left(32));
    if (aSub.Length() + sz.Length() <= aSub.MaxLength()) aSub.Append(sz);
    if (m.w && m.h)
        {
        TBuf<16> q;
        q.Append(_L(", "));
        q.AppendNum(Min(m.w, m.h));
        q.Append('p');
        if (aSub.Length() + q.Length() <= aSub.MaxLength()) aSub.Append(q);
        }
    }

CFbsBitmap* CVideoHost::VideoThumb(TInt aIndex, TInt aSide)
    {
    if (aIndex < 0 || aIndex >= iVids.size()) return NULL;
    CFbsBitmap* b = iView.Thumbs().GetSized(iVids[aIndex], aSide, ETrue);
    return b;
    }

void CVideoHost::VideoPick(TInt aIndex)
    {
    if (aIndex < 0 || aIndex >= iVids.size()) return;
    Play(iVids[aIndex]);
    }

void CVideoHost::GalleryChanged(TInt aWhat)
    {
    if (!(aWhat & EGalLibrary)) return;
    iView.Gal().Lib().listAll(iVids, kVideo);
    // the item numbers may have moved: find this video again by its path
    TInt it = iView.Gal().Find(iPath);
    if (it >= 0) iItem = it;
    if (iVideo) iVideo->DrawDeferred();
    }

void CVideoHost::VideoMenu()
    {
    if (iVideo->Playing()) iVideo->Pause();
    RPointerArray<HBufC> paths;
    HBufC* b = iPath.Alloc();
    if (b) paths.Append(b);
    TRAPD(err, iView.ShareL(paths));
    paths.ResetAndDestroy();
    if (err != KErrNone) iVideo->SetMessage(_L("This video can't be shared"));
    }

void CVideoHost::VideoError(TInt aErr)
    {
    UiLog(_L("video: error %d"), aErr);
    if (aErr == KErrNotSupported || aErr == KErrCorrupt || aErr == -12010 /* KErrMMVideoDevice */)
        iVideo->SetMessage(_L("The phone has no decoder for this video's format"));
    else if (aErr == KErrNoMemory)
        iVideo->SetMessage(_L("Not enough memory to play this video. Close other apps and try again."));
    else if (aErr == KErrInUse)
        iVideo->SetMessage(_L("Another app is using the video player"));
    else
        iVideo->SetMessage(_L("This video can't be played"));
    }

void CVideoHost::Close()
    {
    if (iClosing) return;
    iClosing = ETrue;
    iCloser->CallBack();
    }

TInt CVideoHost::CloseCb(TAny* aSelf)
    {
    CVideoHost* s = static_cast<CVideoHost*>(aSelf);
    s->iView.Pop(ETransFade);            // deletes s
    return 0;
    }
