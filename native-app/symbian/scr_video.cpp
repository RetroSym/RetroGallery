// scr_video: plays a video from the library full screen. The player is RetroTube's
// CVideoScreen (MMF CVideoPlayerUtility): the phone's own hardware decoders play
// MP4 / 3GP / MOV with H.264, MPEG-4 or H.263 up to 1080p, so playback stays smooth
// at every resolution the camera records. A file the phone has no decoder for shows
// a message instead of a frozen picture.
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
private:
    void Close();
    static TInt CloseCb(TAny* aSelf);
    TInt iItem;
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

void CVideoHost::VideoNext()
    {
    Library& lib = iView.Gal().Lib();
    Vec<int> vids;
    lib.listAll(vids, kVideo);
    for (TInt i = 0; i < vids.size(); i++)
        if (vids[i] == iItem)
            {
            // the next one in the library order (wraps round at the end)
            TInt next = i + 1 < vids.size() ? vids[i + 1] : vids[0];
            if (next == iItem) return;
            iVideo->CloseVideo();
            iItem = next;
            iView.Gal().PathOf(iItem, iPath);
            Activated();
            return;
            }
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
