// ui_video: the video screen. A full-screen window-owning control above the main view,
// with CVideoPlayerUtility (MMF, mediaclientvideo.lib) drawing into its window.
// Upright, it is laid out like the phone's own Videos app: the video in a pane at the
// top, the seek bar and buttons right under it (always shown), the title, then the
// other videos to pick from, and a toolbar with Back and Share at the bottom. The
// full-screen button (or a double tap on the video) turns the screen sideways: the
// video fills it and a tap shows the controls for 3 s; there a double tap switches
// between the whole picture and filling the screen. The player draws straight to the
// screen, so nothing is painted over the video: controls sit beside it, and in full
// screen the video is clipped to the band between the bars while they show. All the
// rest is painted with the app's painter into an offscreen bitmap (smooth shapes).
// Draw() only paints from member state: no player or file calls in it.
#ifndef RT_UI_VIDEO_H
#define RT_UI_VIDEO_H
#include <coecntrl.h>
#include <videoplayer.h>
#include "volkeys.h"

class CUiCanvas;
class CUiFonts;
class TUiPainter;
class CFbsBitmap;

class MVideoScreenObserver
{
public:
    virtual void VideoBack() = 0;               // Back pressed: leave the screen
    virtual void VideoEnded() = 0;              // played to the end
    virtual void VideoNext() = 0;               // Next pressed
    virtual void VideoMenu() = 0;               // the "..." button (quality, listen, download...)
    virtual void VideoError(TInt aErr) = 0;     // the phone could not open or play the file
    virtual void VideoStarted() = 0;            // playback (re)started: re-register the keys
    virtual void VideoVolume(TInt aStep) = 0;   // 0..10, the model saves it
    // streaming: the window ended and more is coming / a seek outside the window / where it is
    virtual void VideoWindowEnded() = 0;
    virtual void VideoSeek(TInt aMs) = 0;       // a position in the whole video
    virtual void VideoPosition(TInt aMs) = 0;   // every half second while playing
    // the list under the video (upright layout); none by default
    virtual TInt VideoCount() { return 0; }
    virtual TInt VideoCurrent() { return -1; }
    virtual void VideoRow(TInt /*aIndex*/, TDes& aName, TDes& aSub) { aName.Zero(); aSub.Zero(); }
    virtual CFbsBitmap* VideoThumb(TInt /*aIndex*/, TInt /*aSide*/) { return NULL; }
    virtual void VideoPick(TInt /*aIndex*/) {}
};

class CVideoScreen : public CCoeControl, public MVideoPlayerUtilityObserver, public MVolKeyObserver
{
public:
    static CVideoScreen* NewL(MVideoScreenObserver& aObs);
    ~CVideoScreen();
    // shows the screen (portrait) with a title and the "getting the video" state
    void ShowL(const TDesC& aTitle, const TDesC& aSub);
    void Hide();                                // closes the player, back to portrait
    TBool Shown() const { return iShown; }
    void SetProgress(const TDesC& aText, TInt aPermille);    // aPermille < 0: no bar
    void SetMessage(const TDesC& aText);       // an error or note in the video area
    void SetQualityLabel(const TDesC& aText) { iQuality.Copy(aText.Left(iQuality.MaxLength())); DrawDeferred(); }
    // The next OpenL plays a window of a stream: it starts at aBaseMs of a video of aTotalMs;
    // aLast: the stream ends with it. A whole file: SetWindow(0, 0, ETrue, EFalse).
    void SetWindow(TInt aBaseMs, TInt aTotalMs, TBool aLast, TBool aStream);
    // opens and plays a local MP4 from aStartMs (inside the file)
    void OpenL(const TDesC& aPath, TInt aStartMs);
    void ShowLoading();                         // waiting for the next window
    void CloseVideo();
    TInt PositionMs() const { return iBaseMs + iPosMs; }     // in the whole video
    TBool HasVideo() const { return iState >= EReady; }
    TBool Playing() const { return iState == EPlaying; }
    void Pause();
    void Resume();
    void SetVolumeStep(TInt aStep);            // 0..10
    void SetLandscape(TBool aOn);               // turns the screen only
    TBool Landscape() const { return iLandscape; }
    void SetFull(TBool aOn);                    // full screen (sideways for a wide video)
    TBool Full() const { return iFull; }
    // MVolKeyObserver
    void VolumeKey(TInt aDir);
    void MediaKey(TInt aCmd);
private:
    enum TState { EIdle = 0, EFetching, EOpening, EReady, EPlaying, EPaused, EEnded, EFailed };
    enum TButton { EBtnNone = -1, EBtnBack = 0, EBtnPlay, EBtnNext, EBtnRotate, EBtnMenu, EBtnMute, EBtnAspect,
                   EBtnRew, EBtnFwd, EBtnCount };
    CVideoScreen(MVideoScreenObserver& aObs);
    void ConstructL();
    // CCoeControl
    void Draw(const TRect& aRect) const;
    void SizeChanged();
    void HandlePointerEventL(const TPointerEvent& aEvent);
    TKeyResponse OfferKeyEventL(const TKeyEvent& aKey, TEventCode aType);
    void HandleResourceChange(TInt aType);
    // MVideoPlayerUtilityObserver
    void MvpuoOpenComplete(TInt aError);
    void MvpuoPrepareComplete(TInt aError);
    void MvpuoFrameReady(CFbsBitmap& aFrame, TInt aError);
    void MvpuoPlayComplete(TInt aError);
    void MvpuoEvent(const TMMFEvent& aEvent);

    void Layout();
    void PlaceVideo();                          // display window + scale for the current layout
    void ShowBars(TBool aOn);
    TInt HitButton(const TPoint& aPt) const;
    TBool HitSeek(const TPoint& aPt) const;
    TInt SeekMsAt(TInt aX) const;
    void Press(TInt aBtn);
    void SeekTo(TInt aMs);
    void TogglePlay();
    void Fail(TInt aErr, const TDesC& aText);
    static TInt TickCb(TAny* aSelf);
    void Tick();
    void PaintControls(TBool aVideo) const;     // into iCanvas
    TBool Video() const;
    void ApplyVolume();
    void EnsureCanvasL();
    static void Time(TInt aMs, TDes& aOut);
    TInt TotalMs() const { return iTotalMs > 0 ? iTotalMs : iBaseMs + iDurMs; }
    void PaintDocked(TUiPainter& aP, TBool aVideo) const;     // upright layout
    void PaintFull(TUiPainter& aP, TBool aVideo) const;       // full screen
    void PaintSeek(TUiPainter& aP) const;
    void PaintMessage(TUiPainter& aP, const TRect& aBox) const;
    TRect VisibleVideo() const;                 // where the player draws now (empty: nowhere)
    TInt ListMax() const;
    TInt ListRowAt(const TPoint& aPt) const;
    void ScrollToCurrent();
    void Skip(TInt aMs);

    MVideoScreenObserver& iObs;
    CVideoPlayerUtility* iVp;
    CPeriodic* iTick;                           // 500 ms: position, bar hiding
    TState iState;
    TBool iShown;
    TBool iLandscape;
    TBool iFull;                                // full-screen layout (else the Videos-app layout)
    TBool iFill;                                // zoom to fill the screen (else fit)
    TBool iMuted;
    TInt iVolTicks;                             // volume shown in the top bar
    TInt64 iLastTapUs;                          // for double tap
    CUiCanvas* iCanvas;                         // controls are painted here, then blitted
    CUiFonts* iFonts;
    TBool iBars;                                // landscape: bars shown
    TInt iBarsTicks;                            // ticks left before they hide
    TFileName iPath;
    TInt iStartMs;
    TInt iPosMs, iDurMs;                        // inside the open file
    TInt iBaseMs, iTotalMs;                     // the file's start in the whole video, its length
    TBool iLastWin, iStream;
    TInt iVolStep;
    TSize iFrame;                               // video frame size (0 = unknown)
    TBuf<160> iTitle;
    TBuf<160> iSub;
    TBuf<120> iMsg;
    TBuf<16> iQuality;
    TInt iPermille;
    // layout
    TRect iVideoArea;                           // where the video may go
    TRect iVideoRect;                           // fitted, aspect kept
    TRect iTopBar, iBottomBar;                  // full screen: the bars
    TRect iCtrl, iInfo, iList, iToolbar;        // upright: controls, title, list, toolbar
    TRect iSeek;                                // the seek bar's touch box
    TRect iBtn[EBtnCount];
    // touch
    TInt iDown;                                 // pressed button
    TBool iSeeking;
    TInt iSeekMs;
    TInt iListScroll;                           // pixels scrolled
    TBool iListDown, iListMoved;
    TInt iListDownY, iListStart, iListPress;
};
#endif
