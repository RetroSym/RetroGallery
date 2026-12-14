// ui_video: see ui_video.h
#include <eikenv.h>
#include <eikappui.h>
#include <aknappui.h>
#include <gdi.h>
#include <akndef.h>
#include "ui_video.h"
#include "ui_gfx.h"
#include "log.h"

const TRgb KBg(0x000000);
const TInt KTickUs = 500000;
const TInt KBarsTicks = 6;          // 3 s
const TInt KVolTicks = 4;           // 2 s
const TInt KTopH = 56;              // full screen top bar: back, title, rotate, share
const TInt KBotH = 124;             // full screen bottom bar: times + seek bar, then the buttons
const TInt KCtrlH = 104;            // upright: seek row and buttons under the video
const TInt KInfoH = 58;             // upright: title of the video playing
const TInt KRowH = 72;              // upright: one video in the list
const TInt KToolH = 56;             // upright: Back and Share
const TInt KThumbW = 80, KThumbH = 56;
const TUint32 KVBar = 0x0A0A0A;
const TUint32 KVPanel = 0x141416;
const TUint32 KVTrack = 0x48484A;
const TInt64 KDoubleTapUs = 350000;
const TInt KSkipMs = 10000;

CVideoScreen* CVideoScreen::NewL(MVideoScreenObserver& aObs)
{
    CVideoScreen* s = new (ELeave) CVideoScreen(aObs);
    CleanupStack::PushL(s);
    s->ConstructL();
    CleanupStack::Pop(s);
    return s;
}

CVideoScreen::CVideoScreen(MVideoScreenObserver& aObs)
    : iObs(aObs), iVp(NULL), iTick(NULL), iState(EIdle), iShown(EFalse), iLandscape(EFalse), iFull(EFalse),
      iFill(EFalse), iMuted(EFalse), iVolTicks(0), iLastTapUs(0),
      iCanvas(NULL), iFonts(NULL), iBars(ETrue),
      iBarsTicks(0), iStartMs(0), iPosMs(0), iDurMs(0), iVolStep(5), iPermille(-1), iDown(EBtnNone),
      iSeeking(EFalse), iSeekMs(0), iBaseMs(0), iTotalMs(0), iLastWin(ETrue), iStream(EFalse),
      iListScroll(0), iListDown(EFalse), iListMoved(EFalse), iListDownY(0), iListStart(0), iListPress(-1)
{
}

void CVideoScreen::ConstructL()
{
    CreateWindowL();
    EnableDragEvents();
    Window().SetPointerGrab(ETrue);
    Window().SetBackgroundColor(KBg);
    iTick = CPeriodic::NewL(CActive::EPriorityStandard);
    SetExtentToWholeScreen();
    MakeVisible(EFalse);
    ActivateL();
    iQuality.Zero();
}

void CVideoScreen::EnsureCanvasL()
{
    TSize s = Size();
    if (s.iWidth <= 0 || s.iHeight <= 0) return;
    if (iCanvas && iCanvas->Size() == s) return;
    delete iFonts; iFonts = NULL;              // fonts belong to the old canvas's device
    delete iCanvas; iCanvas = NULL;
    iCanvas = CUiCanvas::NewL(s, EColor16MU);
    iFonts = CUiFonts::NewL(iCanvas->Device());
}

CVideoScreen::~CVideoScreen()
{
    if (iShown) iEikonEnv->EikAppUi()->RemoveFromStack(this);
    CloseVideo();
    delete iTick;
    delete iFonts;
    delete iCanvas;
}

// ------------------------------------------------------------------ show / hide
void CVideoScreen::ShowL(const TDesC& aTitle, const TDesC& aSub)
{
    iTitle.Copy(aTitle.Left(iTitle.MaxLength()));
    iSub.Copy(aSub.Left(iSub.MaxLength()));
    iMsg.Zero();
    iPermille = -1;
    iPosMs = 0;
    iDurMs = 0;
    iBaseMs = iTotalMs = 0;
    iLastWin = ETrue;
    iStream = EFalse;
    if (iState != EPlaying && iState != EPaused) iState = EFetching;
    iFill = EFalse;
    iBars = ETrue;
    iBarsTicks = KBarsTicks;
    if (!iShown) {
        iEikonEnv->EikAppUi()->AddToStackL(this, ECoeStackPriorityDialog);
        iShown = ETrue;
        SetExtentToWholeScreen();
        Window().SetOrdinalPosition(0);
        MakeVisible(ETrue);
        if (!iTick->IsActive()) iTick->Start(KTickUs, KTickUs, TCallBack(TickCb, this));
        LogLine("video: screen shown");
    }
    Layout();
    ScrollToCurrent();
    DrawDeferred();
}

void CVideoScreen::Hide()
{
    if (!iShown) return;
    CloseVideo();
    iState = EIdle;
    iTick->Cancel();
    iFull = EFalse;
    if (iLandscape) SetLandscape(EFalse);
    MakeVisible(EFalse);
    iEikonEnv->EikAppUi()->RemoveFromStack(this);
    iShown = EFalse;
    LogLine("video: screen hidden");
}

void CVideoScreen::SetProgress(const TDesC& aText, TInt aPermille)
{
    iMsg.Copy(aText.Left(iMsg.MaxLength()));
    iPermille = aPermille;
    if (iState < EOpening || iState == EFailed) iState = EFetching;
    DrawDeferred();
}

void CVideoScreen::SetMessage(const TDesC& aText)
{
    iMsg.Copy(aText.Left(iMsg.MaxLength()));
    iPermille = -1;
    DrawDeferred();
}

// ------------------------------------------------------------------ player
void CVideoScreen::SetWindow(TInt aBaseMs, TInt aTotalMs, TBool aLast, TBool aStream)
{
    iBaseMs = Max(0, aBaseMs);
    iTotalMs = Max(0, aTotalMs);
    iLastWin = aLast;
    iStream = aStream;
}

void CVideoScreen::ShowLoading()
{
    iState = EFetching;
    iMsg.Copy(_L("Loading"));
    iPermille = -1;
    DrawDeferred();
}

void CVideoScreen::OpenL(const TDesC& aPath, TInt aStartMs)
{
    CloseVideo();
    iPath = aPath;
    iStartMs = aStartMs;
    iFrame = TSize(0, 0);
    iMsg.Zero();
    iPermille = -1;
    Layout();
    CCoeEnv* env = CCoeEnv::Static();
    iVp = CVideoPlayerUtility::NewL(*this, EMdaPriorityNormal, EMdaPriorityPreferenceTimeAndQuality,
                                    env->WsSession(), *env->ScreenDevice(), Window(), iVideoArea,
                                    iVideoArea);
    iState = EOpening;
    LogLine("video: open");
    iVp->OpenFileL(aPath);
    DrawDeferred();
}

void CVideoScreen::CloseVideo()
{
    if (!iVp) return;
    iVp->Stop();
    iVp->Close();
    delete iVp;
    iVp = NULL;
    if (iState != EFailed) iState = EIdle;
}

void CVideoScreen::MvpuoOpenComplete(TInt aError)
{
    LogF("video: open complete %d", aError);
    if (aError != KErrNone) { Fail(aError, _L("The phone cannot open this video")); return; }
    iVp->Prepare();
}

void CVideoScreen::MvpuoPrepareComplete(TInt aError)
{
    LogF("video: prepared %d", aError);
    if (aError != KErrNone) { Fail(aError, _L("The phone cannot play this video")); return; }
    TRAP_IGNORE(iVp->VideoFrameSizeL(iFrame));
    TRAP_IGNORE(iDurMs = (TInt)(iVp->DurationL().Int64() / 1000));
    LogF("video: frame %dx%d, %d ms", iFrame.iWidth, iFrame.iHeight, iDurMs);
    iState = EReady;                            // before the volume and the window: both need it
    ApplyVolume();
    // like the phone's Videos app: it starts in the pane at the top; the full-screen
    // button or a double tap turns the screen
    PlaceVideo();
    DrawDeferred();
    if (iStartMs > 0) TRAP_IGNORE(iVp->SetPositionL(TTimeIntervalMicroSeconds((TInt64)iStartMs * 1000)));
    iPosMs = iStartMs;
    Resume();
}

void CVideoScreen::MvpuoFrameReady(CFbsBitmap& /*aFrame*/, TInt /*aError*/) {}

void CVideoScreen::MvpuoPlayComplete(TInt aError)
{
    LogF("video: play complete %d", aError);
    if (aError != KErrNone) { Fail(aError, _L("Playback stopped with an error")); return; }
    if (!iLastWin) {                // a stream: the next window follows
        iPosMs = iDurMs;
        ShowLoading();
        iObs.VideoWindowEnded();
        return;
    }
    iState = EEnded;
    iPosMs = iDurMs;
    ShowBars(ETrue);
    DrawDeferred();
    iObs.VideoEnded();
}

void CVideoScreen::MvpuoEvent(const TMMFEvent& aEvent)
{
    LogF("video: event %x %d", aEvent.iEventType.iUid, aEvent.iErrorCode);
}

void CVideoScreen::Fail(TInt aErr, const TDesC& aText)
{
    LogF("video: failed %d", aErr);
    CloseVideo();
    iState = EFailed;
    iMsg.Copy(aText.Left(iMsg.MaxLength() - 12));
    iMsg.AppendFormat(_L(" (%d)"), aErr);
    ShowBars(ETrue);
    DrawDeferred();
    iObs.VideoError(aErr);
}

void CVideoScreen::Pause()
{
    if (!iVp || iState != EPlaying) return;
    TRAPD(err, iVp->PauseL());
    if (err == KErrNone) iState = EPaused;
    ShowBars(ETrue);
    DrawDeferred();
}

void CVideoScreen::Resume()
{
    if (!iVp) return;
    if (iState == EEnded && iStream && iBaseMs > 0) {   // a stream ended: from the start again
        ShowLoading();
        iObs.VideoSeek(0);
        return;
    }
    if (iState == EEnded) {
        TRAP_IGNORE(iVp->SetPositionL(TTimeIntervalMicroSeconds(0)));
        iPosMs = 0;
    }
    if (iState != EReady && iState != EPaused && iState != EEnded) return;
    iVp->Play();
    iState = EPlaying;
    iBarsTicks = KBarsTicks;
    DrawDeferred();
    iObs.VideoStarted();
}

void CVideoScreen::TogglePlay()
{
    if (iState == EPlaying) Pause();
    else Resume();
}

void CVideoScreen::SetVolumeStep(TInt aStep)
{
    iVolStep = Max(0, Min(10, aStep));
    ApplyVolume();
}

void CVideoScreen::ApplyVolume()
{
    if (!iVp || iState < EReady) return;
    TInt max = iVp->MaxVolume();
    TRAP_IGNORE(iVp->SetVolumeL(iMuted ? 0 : max * iVolStep / 10));
}

void CVideoScreen::VolumeKey(TInt aDir)
{
    iMuted = EFalse;
    SetVolumeStep(iVolStep + aDir);
    iObs.VideoVolume(iVolStep);
    iVolTicks = KVolTicks;
    ShowBars(ETrue);
    DrawDeferred();
}

void CVideoScreen::MediaKey(TInt aCmd)
{
    switch (aCmd) {
    case 1: Resume(); break;
    case 2: Pause(); break;
    case 6: TogglePlay(); break;
    case 4: iObs.VideoNext(); break;
    default: break;
    }
}

// ------------------------------------------------------------------ layout
void CVideoScreen::SizeChanged()
{
    TRAPD(err, EnsureCanvasL());
    if (err != KErrNone) LogF("video: canvas %d", err);
    Layout();
    PlaceVideo();
    DrawDeferred();
}

void CVideoScreen::HandleResourceChange(TInt aType)
{
    CCoeControl::HandleResourceChange(aType);
    if (aType == KEikDynamicLayoutVariantSwitch) SetExtentToWholeScreen();
}

void CVideoScreen::Layout()
{
    TSize s = Size();
    TInt w = s.iWidth, h = s.iHeight;
    if (w <= 0 || h <= 0) return;
    for (TInt i = 0; i < EBtnCount; i++) iBtn[i] = TRect();
    iTopBar = iBottomBar = iCtrl = iInfo = iList = iToolbar = TRect();
    if (!iFull) {
        // upright, like the Videos app: the video pane takes the picture's shape
        TInt ph = w * 9 / 16;
        if (iFrame.iWidth > 0 && iFrame.iHeight > 0)
            ph = (TInt)((TInt64)w * iFrame.iHeight / iFrame.iWidth);
        ph = Max(w * 9 / 16, Min(ph, w * 3 / 4)); // a tall video: 4:3 pane at most, the list stays in view
        iVideoArea = TRect(0, 0, w, ph);
        iCtrl = TRect(0, ph, w, ph + KCtrlH);
        iInfo = TRect(0, iCtrl.iBr.iY, w, iCtrl.iBr.iY + KInfoH);
        iToolbar = TRect(0, h - KToolH, w, h);
        iList = TRect(0, iInfo.iBr.iY, w, iToolbar.iTl.iY);
        iSeek = TRect(66, ph + 6, w - 66, ph + 44);
        TInt by = ph + 46, cx = w / 2;
        iBtn[EBtnPlay] = TRect(cx - 36, by, cx + 36, by + 54);
        iBtn[EBtnRew] = TRect(cx - 112, by, cx - 44, by + 54);
        iBtn[EBtnFwd] = TRect(cx + 44, by, cx + 112, by + 54);
        iBtn[EBtnMute] = TRect(4, by, 64, by + 54);
        iBtn[EBtnRotate] = TRect(w - 64, by, w - 4, by + 54);
        iBtn[EBtnBack] = TRect(0, iToolbar.iTl.iY, 72, h);
        iBtn[EBtnMenu] = TRect(w - 72, iToolbar.iTl.iY, w, h);
    } else {
        // full screen: the video fills it, the bars come and go over it
        iVideoArea = TRect(0, 0, w, h);
        iTopBar = TRect(0, 0, w, KTopH);
        iBottomBar = TRect(0, h - KBotH, w, h);
        iSeek = TRect(80, h - KBotH + 4, w - 80, h - KBotH + 52);
        iBtn[EBtnBack] = TRect(0, 0, 60, KTopH);
        iBtn[EBtnMenu] = TRect(w - 60, 0, w, KTopH);
        TInt by = h - 68, cx = w / 2;
        if (w >= 500) {
            iBtn[EBtnPlay] = TRect(cx - 40, by, cx + 40, by + 64);
            iBtn[EBtnRew] = TRect(cx - 124, by, cx - 56, by + 64);
            iBtn[EBtnFwd] = TRect(cx + 56, by, cx + 124, by + 64);
            iBtn[EBtnMute] = TRect(8, by, 76, by + 64);
            iBtn[EBtnAspect] = TRect(w - 152, by, w - 84, by + 64);
            iBtn[EBtnRotate] = TRect(w - 76, by, w - 8, by + 64);
        } else {
            // a tall video full screen, upright: five across, fit / fill in the top bar
            TInt k[5] = { EBtnMute, EBtnRew, EBtnPlay, EBtnFwd, EBtnRotate };
            for (TInt i = 0; i < 5; i++) {
                TInt c = w * (2 * i + 1) / 10;
                iBtn[k[i]] = TRect(c - 32, by, c + 32, by + 64);
            }
            iBtn[EBtnAspect] = TRect(w - 116, 0, w - 60, KTopH);
        }
    }
    // the frame in its area: whole (fit) or, full screen only, filling it; aspect kept
    iVideoRect = iVideoArea;
    if (iFrame.iWidth > 0 && iFrame.iHeight > 0) {
        TBool fill = iFill && iFull;
        TInt aw = iVideoArea.Width(), ah = iVideoArea.Height();
        TInt fw = aw, fh = (TInt)((TInt64)aw * iFrame.iHeight / iFrame.iWidth);
        if (fill ? fh < ah : fh > ah) { fh = ah; fw = (TInt)((TInt64)ah * iFrame.iWidth / iFrame.iHeight); }
        TPoint tl(iVideoArea.iTl.iX + (aw - fw) / 2, iVideoArea.iTl.iY + (ah - fh) / 2);
        iVideoRect = TRect(tl, TSize(fw, fh));
    }
    iListScroll = Max(0, Min(iListScroll, ListMax()));
}

TRect CVideoScreen::VisibleVideo() const
{
    if (!Video()) return TRect();
    TRect v(iVideoRect);
    v.Intersection(iVideoArea);
    if (iFull && iBars) {
        TRect band(0, iTopBar.iBr.iY, Size().iWidth, iBottomBar.iTl.iY);
        v.Intersection(band);
    }
    return v;
}

void CVideoScreen::PlaceVideo()
{
    if (!iVp || iState < EReady) return;
    Layout();
    TPoint off = PositionRelativeToScreen();
    TRect win(iVideoRect);
    win.Move(off);
    TRect clip(VisibleVideo());
    clip.Move(off);
    CCoeEnv* env = CCoeEnv::Static();
    TRAPD(err, iVp->SetDisplayWindowL(env->WsSession(), *env->ScreenDevice(), Window(), win, clip));
    if (iFrame.iWidth > 0 && iFrame.iHeight > 0) {
        TReal32 sx = 100.0f * iVideoRect.Width() / iFrame.iWidth;
        TReal32 sy = 100.0f * iVideoRect.Height() / iFrame.iHeight;
        TRAPD(e2, iVp->SetScaleFactorL(sx, sy, ETrue));
        if (e2 != KErrNone) LogF("video: scale %d", e2);
    }
    LogF("video: window %d,%d %dx%d (%d)", win.iTl.iX, win.iTl.iY, win.Width(), win.Height(), err);
}

void CVideoScreen::ShowBars(TBool aOn)
{
    iBarsTicks = KBarsTicks;
    if (!iFull) aOn = ETrue;               // upright, the controls always show
    if (aOn == iBars) return;
    iBars = aOn;
    PlaceVideo();
    DrawDeferred();
}

void CVideoScreen::SetLandscape(TBool aOn)
{
    if (aOn == iLandscape) return;
    iLandscape = aOn;
    CAknAppUi* ui = static_cast<CAknAppUi*>(iEikonEnv->EikAppUi());
    TRAPD(err, ui->SetOrientationL(aOn ? CAknAppUiBase::EAppUiOrientationLandscape
                                       : CAknAppUiBase::EAppUiOrientationPortrait));
    LogF("video: %s (%d)", aOn ? "landscape" : "portrait", err);
    if (err != KErrNone) iLandscape = !aOn;
}

// full screen: a wide video turns the screen sideways, a tall one stays upright
void CVideoScreen::SetFull(TBool aOn)
{
    if (aOn == iFull) return;
    iFull = aOn;
    TBool wide = iFrame.iWidth <= 0 || iFrame.iWidth >= iFrame.iHeight;
    SetLandscape(aOn && wide);
    iBars = ETrue;
    iBarsTicks = KBarsTicks;
    SetExtentToWholeScreen();       // SizeChanged lays out and places the video
    Layout();
    PlaceVideo();
    DrawDeferred();
}

// ------------------------------------------------------------------ list
TInt CVideoScreen::ListMax() const
{
    if (iList.IsEmpty()) return 0;
    return Max(0, iObs.VideoCount() * KRowH - iList.Height());
}

TInt CVideoScreen::ListRowAt(const TPoint& aPt) const
{
    if (iFull || !iList.Contains(aPt)) return -1;
    TInt i = (aPt.iY - iList.iTl.iY + iListScroll) / KRowH;
    return i < iObs.VideoCount() ? i : -1;
}

void CVideoScreen::ScrollToCurrent()
{
    TInt cur = iObs.VideoCurrent();
    if (cur < 0 || iList.IsEmpty()) return;
    TInt top = cur * KRowH, bottom = top + KRowH;
    if (top < iListScroll) iListScroll = top;
    else if (bottom > iListScroll + iList.Height()) iListScroll = bottom - iList.Height();
    iListScroll = Max(0, Min(iListScroll, ListMax()));
}

// ------------------------------------------------------------------ clock
TInt CVideoScreen::TickCb(TAny* aSelf)
{
    static_cast<CVideoScreen*>(aSelf)->Tick();
    return 0;
}

void CVideoScreen::Tick()
{
    if (iVp && iState == EPlaying && !iSeeking) {
        TRAP_IGNORE(iPosMs = (TInt)(iVp->PositionL().Int64() / 1000));
        if (iStream) iObs.VideoPosition(iBaseMs + iPosMs);
    }
    if (iVolTicks > 0 && --iVolTicks == 0) DrawDeferred();
    if (iFull && iBars && iState == EPlaying && !iSeeking && iDown == EBtnNone && iVolTicks == 0) {
        if (--iBarsTicks <= 0) ShowBars(EFalse);
    }
    if ((iState == EPlaying && iBars) || iSeeking) DrawDeferred();
}

// ------------------------------------------------------------------ touch and keys
TInt CVideoScreen::HitButton(const TPoint& aPt) const
{
    if (!iBars) return EBtnNone;
    for (TInt i = 0; i < EBtnCount; i++) {
        if (iBtn[i].IsEmpty()) continue;
        if (iBtn[i].Contains(aPt)) return i;
    }
    return EBtnNone;
}

TBool CVideoScreen::HitSeek(const TPoint& aPt) const
{
    if (TotalMs() <= 0 || !iBars) return EFalse;
    TRect r(iSeek);
    r.Grow(40, 6);
    return r.Contains(aPt);
}

TInt CVideoScreen::SeekMsAt(TInt aX) const
{
    TInt x = Max(iSeek.iTl.iX, Min(iSeek.iBr.iX, aX)) - iSeek.iTl.iX;
    return (TInt)((TInt64)TotalMs() * x / Max(1, iSeek.Width()));
}

void CVideoScreen::HandlePointerEventL(const TPointerEvent& aEvent)
{
    TPoint pt = aEvent.iPosition;
    switch (aEvent.iType) {
    case TPointerEvent::EButton1Down:
        iListDown = EFalse;
        iListPress = -1;
        iDown = HitButton(pt);
        if (iDown == EBtnNone && HitSeek(pt) && (iVp || iStream)) {
            iSeeking = ETrue;
            iSeekMs = SeekMsAt(pt.iX);
        } else if (iDown == EBtnNone && !iFull && iList.Contains(pt)) {
            iListDown = ETrue;
            iListMoved = EFalse;
            iListDownY = pt.iY;
            iListStart = iListScroll;
            iListPress = ListRowAt(pt);
        }
        iBarsTicks = KBarsTicks;
        DrawDeferred();
        break;
    case TPointerEvent::EDrag:
        if (iSeeking) { iSeekMs = SeekMsAt(pt.iX); DrawDeferred(); }
        else if (iListDown) {
            TInt dy = pt.iY - iListDownY;
            if (!iListMoved && Abs(dy) > 8) { iListMoved = ETrue; iListPress = -1; }
            if (iListMoved) {
                iListScroll = Max(0, Min(iListStart - dy, ListMax()));
                DrawDeferred();
            }
        }
        break;
    case TPointerEvent::EButton1Up:
        if (iSeeking) {
            iSeeking = EFalse;
            iSeekMs = SeekMsAt(pt.iX);
            SeekTo(iSeekMs);
            DrawDeferred();
        } else if (iListDown) {
            iListDown = EFalse;
            TInt row = iListPress;
            iListPress = -1;
            DrawDeferred();
            if (!iListMoved && row >= 0 && ListRowAt(pt) == row && row != iObs.VideoCurrent())
                iObs.VideoPick(row);
        } else if (iDown != EBtnNone) {
            TInt b = iDown;
            iDown = EBtnNone;
            DrawDeferred();
            if (HitButton(pt) == b) Press(b);
        } else if (iVideoArea.Contains(pt)) {
            TTime now;
            now.UniversalTime();
            TInt64 us = now.Int64();
            TBool onBar = iFull && iBars && (iTopBar.Contains(pt) || iBottomBar.Contains(pt));
            if (onBar) break;
            if (iLastTapUs && us - iLastTapUs < KDoubleTapUs) {
                iLastTapUs = 0;
                if (!iFull) { SetFull(ETrue); break; }        // upright: to full screen
                // full screen: whole picture <-> fill the screen (the first tap's
                // show/hide of the bars is undone)
                iFill = !iFill;
                ShowBars(!iBars);
                PlaceVideo();
                DrawDeferred();
            } else {
                iLastTapUs = us;
                if (iFull) ShowBars(!iBars);
            }
        }
        break;
    default:
        break;
    }
}

// The Helix video controller ignores SetPositionL while it plays (the bar only moved
// when paused), so pause, move, and play again.
void CVideoScreen::SeekTo(TInt aMs)
{
    TInt local = aMs - iBaseMs;
    // inside the open file (a whole file, or the stream window that holds aMs)
    if (iVp && iState >= EReady && local >= 0 && (local < iDurMs - 300 || iLastWin)) {
        TBool wasPlaying = (iState == EPlaying);
        if (wasPlaying) TRAP_IGNORE(iVp->PauseL());
        TRAPD(err, iVp->SetPositionL(TTimeIntervalMicroSeconds((TInt64)local * 1000)));
        LogF("video: seek %d ms (%d)%s", aMs, err, wasPlaying ? " while playing" : "");
        iPosMs = local;
        if (wasPlaying) iVp->Play();
        else if (iState == EEnded) iState = EPaused;
        return;
    }
    if (!iStream) return;
    // elsewhere in a stream: the model gets a window from there
    LogF("video: seek %d ms outside the window", aMs);
    if (iVp) TRAP_IGNORE(iVp->PauseL());
    iPosMs = local;
    ShowLoading();
    iObs.VideoSeek(aMs);
}

void CVideoScreen::Skip(TInt aMs)
{
    TInt dur = TotalMs();
    if (dur <= 0 || (!iVp && !iStream)) return;
    TInt to = Max(0, Min(iBaseMs + iPosMs + aMs, dur - 500));
    SeekTo(to);
    DrawDeferred();
}

void CVideoScreen::Press(TInt aBtn)
{
    switch (aBtn) {
    case EBtnBack:
        if (iFull) SetFull(EFalse);            // full screen: back to the list first
        else iObs.VideoBack();
        break;
    case EBtnPlay: TogglePlay(); break;
    case EBtnNext: iObs.VideoNext(); break;
    case EBtnRew: Skip(-KSkipMs); break;
    case EBtnFwd: Skip(KSkipMs); break;
    case EBtnRotate: SetFull(!iFull); break;
    case EBtnMenu: iObs.VideoMenu(); break;
    case EBtnMute: iMuted = !iMuted; ApplyVolume(); iVolTicks = KVolTicks; DrawDeferred(); break;
    case EBtnAspect: iFill = !iFill; PlaceVideo(); DrawDeferred(); break;
    default: break;
    }
}

TKeyResponse CVideoScreen::OfferKeyEventL(const TKeyEvent& aKey, TEventCode aType)
{
    if (!iShown) return EKeyWasNotConsumed;
    if (aType != EEventKey) return EKeyWasConsumed;
    switch (aKey.iCode) {
    case EKeyEscape:
    case EKeyBackspace:
    case EKeyDevice1:           // right softkey
        Press(EBtnBack);
        break;
    case EKeyDevice3:
        TogglePlay();
        ShowBars(ETrue);
        break;
    case EKeyLeftArrow: Skip(-KSkipMs); break;
    case EKeyRightArrow: Skip(KSkipMs); break;
    default:
        break;
    }
    return EKeyWasConsumed;
}

// ------------------------------------------------------------------ drawing (state only)
void CVideoScreen::Time(TInt aMs, TDes& aOut)
{
    TInt s = Max(0, aMs / 1000);
    if (s >= 3600) aOut.Format(_L("%d:%02d:%02d"), s / 3600, (s / 60) % 60, s % 60);
    else aOut.Format(_L("%d:%02d"), s / 60, s % 60);
}

TBool CVideoScreen::Video() const
{
    return iVp && iState >= EReady && iState != EFailed;
}

// speaker: box and cone, with waves or a cross
static void Speaker(TUiPainter& aP, TInt cx, TInt cy, TBool aOn, TInt aLevel, TUint32 aCol)
{
    TPoint cone[4] = { TPoint(cx - 9, cy - 4), TPoint(cx - 2, cy - 10), TPoint(cx - 2, cy + 10), TPoint(cx - 9, cy + 4) };
    aP.Rect(cx - 13, cy - 4, cx - 8, cy + 5, aCol);
    aP.Poly(cone, 4, aCol);
    if (!aOn) {
        TPoint a[2] = { TPoint(cx + 3, cy - 5), TPoint(cx + 12, cy + 4) };
        TPoint b[2] = { TPoint(cx + 12, cy - 5), TPoint(cx + 3, cy + 4) };
        aP.Lines(a, 2, aCol, 2);
        aP.Lines(b, 2, aCol, 2);
        return;
    }
    if (aLevel > 0) {
        TPoint w1[3] = { TPoint(cx + 3, cy - 4), TPoint(cx + 6, cy), TPoint(cx + 3, cy + 4) };
        aP.Lines(w1, 3, aCol, 2);
    }
    if (aLevel > 5) {
        TPoint w2[3] = { TPoint(cx + 7, cy - 8), TPoint(cx + 12, cy), TPoint(cx + 7, cy + 8) };
        aP.Lines(w2, 3, aCol, 2);
    }
}

// two triangles pointing left (rewind) or right (forward)
static void Skipper(TUiPainter& aP, TInt cx, TInt cy, TInt aDir, TUint32 aCol)
{
    for (TInt k = 0; k < 2; k++) {
        TInt x = cx + aDir * (k == 0 ? -6 : 6);
        TPoint t[3] = { TPoint(x - aDir * 6, cy - 8), TPoint(x + aDir * 6, cy), TPoint(x - aDir * 6, cy + 8) };
        aP.Poly(t, 3, aCol);
    }
}

// four corners: an open frame (go full screen) or corners turned in (leave it)
static void Corners(TUiPainter& aP, TInt cx, TInt cy, TBool aIn, TUint32 aCol)
{
    const TInt d = 11, l = 6;
    for (TInt sx = -1; sx <= 1; sx += 2)
        for (TInt sy = -1; sy <= 1; sy += 2) {
            if (!aIn) {
                TInt x = cx + sx * d, y = cy + sy * d;
                TPoint c[3] = { TPoint(x, y - sy * l), TPoint(x, y), TPoint(x - sx * l, y) };
                aP.Lines(c, 3, aCol, 2);
            } else {
                TInt x = cx + sx * (d - l), y = cy + sy * (d - l);
                TPoint c[3] = { TPoint(x, y + sy * l), TPoint(x, y), TPoint(x + sx * l, y) };
                aP.Lines(c, 3, aCol, 2);
            }
        }
}

void CVideoScreen::PaintSeek(TUiPainter& p) const
{
    TInt dur = TotalMs();
    TInt ty = iSeek.Center().iY;
    TInt x0 = iSeek.iTl.iX, x1 = iSeek.iBr.iX;
    TInt pos = iSeeking ? iSeekMs : iBaseMs + iPosMs;
    pos = dur > 0 ? Max(0, Min(pos, dur)) : 0;
    TInt xp = dur > 0 ? x0 + (TInt)((TInt64)(x1 - x0) * pos / dur) : x0;
    p.RRect(x0, ty - 2, x1, ty + 2, 2, KVTrack);
    if (xp > x0 + 1) p.RRect(x0, ty - 2, xp, ty + 2, 2, KUiAcc);
    if (dur > 0) p.Circle(xp, ty, iSeeking ? 11 : 8, KUiFg);
    TBuf<20> a, b;
    Time(pos, a);
    Time(dur, b);
    p.Text(x0 - 12 - p.Width(a, 14), ty - 9, a, KUiFg, 14);
    p.Text(x1 + 12, ty - 9, b, KUiSub, 14);
}

void CVideoScreen::PaintMessage(TUiPainter& p, const TRect& aBox) const
{
    TInt cy = aBox.Center().iY;
    TInt w = aBox.Width();
    if (iMsg.Length()) {
        TUint32 col = iState == EFailed ? KUiErr : KUiSub;
        TInt lines = p.Wrap(iMsg, aBox.iTl.iX + 24, 0, w - 48, 15, col, 3, EFalse, 0, EFalse);
        p.Wrap(iMsg, aBox.iTl.iX + 24, cy - lines * 20 / 2, w - 48, 15, col, 3, EFalse, 0, ETrue);
    } else if (iState == EOpening || iState == EFetching) {
        p.Ring(aBox.Center().iX, cy, 18, 0x3A3A3C, 3);
    }
    if (iPermille >= 0) {
        TInt x0 = aBox.iTl.iX + 60, x1 = aBox.iBr.iX - 60;
        p.RRect(x0, cy + 30, x1, cy + 34, 2, KVTrack);
        p.RRect(x0, cy + 30, x0 + (x1 - x0) * Min(iPermille, 1000) / 1000, cy + 34, 2, KUiAcc);
    }
}

void CVideoScreen::PaintDocked(TUiPainter& p, TBool aVideo) const
{
    TInt w = Size().iWidth, h = Size().iHeight;
    // the video pane (black; the player draws inside it)
    p.Rect(0, 0, w, iVideoArea.iBr.iY, 0x000000);
    if (!aVideo) PaintMessage(p, iVideoArea);
    // controls under the video
    p.Rect(iCtrl.iTl.iX, iCtrl.iTl.iY, iCtrl.iBr.iX, iCtrl.iBr.iY, KVPanel);
    PaintSeek(p);
    TPoint c = iBtn[EBtnPlay].Center();
    TUint32 pc = iDown == EBtnPlay ? KUiAcc : KUiFg;
    p.Circle(c.iX, c.iY, 24, iDown == EBtnPlay ? 0x2C3E5C : 0x26262A);
    if (iState == EPlaying) p.Icon(EIcPause, c.iX, c.iY, 20, pc);
    else p.Icon(EIcPlay, c.iX + 2, c.iY, 20, pc);
    TPoint r = iBtn[EBtnRew].Center();
    Skipper(p, r.iX, r.iY, -1, iDown == EBtnRew ? KUiAcc : KUiFg);
    TPoint f = iBtn[EBtnFwd].Center();
    Skipper(p, f.iX, f.iY, 1, iDown == EBtnFwd ? KUiAcc : KUiFg);
    TPoint m = iBtn[EBtnMute].Center();
    Speaker(p, m.iX + 2, m.iY, !iMuted, iVolStep, iDown == EBtnMute ? KUiAcc : KUiSub);
    TPoint o = iBtn[EBtnRotate].Center();
    Corners(p, o.iX, o.iY, EFalse, iDown == EBtnRotate ? KUiAcc : KUiSub);
    // what is playing (or the volume while the keys are used)
    TInt iy = iInfo.iTl.iY;
    p.Rect(0, iy, w, iInfo.iBr.iY, 0x000000);
    if (iVolTicks > 0) {
        Speaker(p, 30, iy + KInfoH / 2, !iMuted, iVolStep, KUiFg);
        TInt x = 60;
        for (TInt i = 0; i < 10; i++) {
            TInt bh = 6 + i * 2;
            p.RRect(x + i * 14, iy + KInfoH / 2 + 10 - bh, x + i * 14 + 9, iy + KInfoH / 2 + 10, 2,
                    (!iMuted && i < iVolStep) ? KUiAcc : KVTrack);
        }
    } else {
        p.TextFit(16, iy + 8, iTitle, KUiFg, 18, w - 32, ETrue);
        TBool err = aVideo && iMsg.Length() && iState == EFailed;
        const TDesC& sub = (aVideo && iMsg.Length()) ? static_cast<const TDesC&>(iMsg) : static_cast<const TDesC&>(iSub);
        p.TextFit(16, iy + 33, sub, err ? KUiErr : KUiSub, 13, w - 32);
    }
    p.Rect(0, iInfo.iBr.iY - 1, w, iInfo.iBr.iY, KUiLine);
    // the other videos
    TInt n = iObs.VideoCount(), cur = iObs.VideoCurrent();
    p.SetClip(iList);
    p.Rect(0, iList.iTl.iY, w, iList.iBr.iY, 0x000000);
    TInt first = iListScroll / KRowH;
    TBuf<128> name;
    TBuf<64> sub;
    for (TInt i = first; i < n; i++) {
        TInt y = iList.iTl.iY + i * KRowH - iListScroll;
        if (y >= iList.iBr.iY) break;
        if (i == cur) p.Rect(0, y, w, y + KRowH, KUiTint);
        else if (i == iListPress) p.Rect(0, y, w, y + KRowH, 0x1C1C1E);
        TInt tx = 12, ty = y + (KRowH - KThumbH) / 2;
        CFbsBitmap* t = iObs.VideoThumb(i, KThumbW);
        if (t) {
            // the square thumbnail's middle band, at its own size: sharp
            TSize ts = t->SizeInPixels();
            TInt sy = Max(0, (ts.iHeight - KThumbH) / 2);
            p.Gc().BitBlt(TPoint(tx, ty), t, TRect(TPoint(0, sy), TSize(Min(ts.iWidth, KThumbW), Min(ts.iHeight, KThumbH))));
        } else {
            p.RRect(tx, ty, tx + KThumbW, ty + KThumbH, 4, KUiCell);
        }
        iObs.VideoRow(i, name, sub);
        TInt lx = tx + KThumbW + 14, lw = w - lx - 12;
        p.TextFit(lx, y + 14, name, i == cur ? KUiAcc : KUiFg, 17, lw, i == cur);
        TBuf<80> line;
        if (i == cur) line.Copy(iState == EPlaying ? _L("Playing, ") : _L("Paused, "));
        line.Append(sub.Left(line.MaxLength() - line.Length()));
        p.TextFit(lx, y + 39, line, KUiSub, 13, lw);
        p.Rect(lx, y + KRowH - 1, w, y + KRowH, KUiLine);
    }
    if (n == 0) p.TextCentre(w / 2, iList.iTl.iY + 24, _L("No other videos"), KUiDim, 14);
    p.NoClip();
    // toolbar: Back and Share
    p.Rect(0, iToolbar.iTl.iY, w, h, KVPanel);
    p.Rect(0, iToolbar.iTl.iY, w, iToolbar.iTl.iY + 1, KUiLine);
    TPoint b = iBtn[EBtnBack].Center();
    p.Icon(EIcBack, b.iX, b.iY, 22, iDown == EBtnBack ? KUiAcc : KUiFg);
    TPoint s = iBtn[EBtnMenu].Center();
    p.Icon(EIcShare, s.iX, s.iY, 22, iDown == EBtnMenu ? KUiAcc : KUiFg);
}

void CVideoScreen::PaintFull(TUiPainter& p, TBool aVideo) const
{
    TInt w = Size().iWidth, h = Size().iHeight;
    p.Rect(0, 0, w, h, 0x000000);
    if (!aVideo) PaintMessage(p, TRect(0, 0, w, h));
    if (!iBars) return;
    // top bar
    p.Rect(0, 0, w, KTopH, KVBar);
    p.Icon(EIcBack, 30, KTopH / 2, 22, iDown == EBtnBack ? KUiAcc : KUiFg);
    p.Icon(EIcShare, w - 30, KTopH / 2, 22, iDown == EBtnMenu ? KUiAcc : KUiFg);
    TInt tx = 64, tw = (iBtn[EBtnAspect].iTl.iY < KTopH ? iBtn[EBtnAspect].iTl.iX : w - 64) - tx - 4;
    if (iVolTicks > 0) {
        Speaker(p, tx + 14, KTopH / 2, !iMuted, iVolStep, KUiFg);
        TInt x = tx + 40;
        for (TInt i = 0; i < 10; i++) {
            TInt bh = 6 + i * 2;
            p.RRect(x + i * 11, KTopH / 2 + 11 - bh, x + i * 11 + 7, KTopH / 2 + 11, 2,
                    (!iMuted && i < iVolStep) ? KUiAcc : KVTrack);
        }
    } else {
        p.TextFit(tx, 8, iTitle, KUiFg, 17, tw, ETrue);
        const TDesC& sub = (aVideo && iMsg.Length()) ? static_cast<const TDesC&>(iMsg) : static_cast<const TDesC&>(iSub);
        p.TextFit(tx, 31, sub, (aVideo && iMsg.Length() && iState == EFailed) ? KUiErr : KUiSub, 13, tw);
    }
    // bottom bar
    p.Rect(0, h - KBotH, w, h, KVBar);
    if (TotalMs() > 0) PaintSeek(p);
    TPoint c = iBtn[EBtnPlay].Center();
    TUint32 pc = iDown == EBtnPlay ? KUiAcc : KUiFg;
    p.Circle(c.iX, c.iY, 26, iDown == EBtnPlay ? 0x2C3E5C : 0x26262A);
    if (iState == EPlaying) p.Icon(EIcPause, c.iX, c.iY, 22, pc);
    else p.Icon(EIcPlay, c.iX + 2, c.iY, 22, pc);
    TPoint r = iBtn[EBtnRew].Center();
    Skipper(p, r.iX, r.iY, -1, iDown == EBtnRew ? KUiAcc : KUiFg);
    TPoint f = iBtn[EBtnFwd].Center();
    Skipper(p, f.iX, f.iY, 1, iDown == EBtnFwd ? KUiAcc : KUiFg);
    TPoint m = iBtn[EBtnMute].Center();
    Speaker(p, m.iX, m.iY, !iMuted, iVolStep, iDown == EBtnMute ? KUiAcc : KUiFg);
    TPoint a = iBtn[EBtnAspect].Center();
    TUint32 fc = iDown == EBtnAspect ? KUiAcc : KUiFg;
    // a frame; inside it the picture fills it (zoom on) or sits in it (whole picture)
    TPoint fr[5] = { TPoint(a.iX - 13, a.iY - 9), TPoint(a.iX + 13, a.iY - 9), TPoint(a.iX + 13, a.iY + 9),
                     TPoint(a.iX - 13, a.iY + 9), TPoint(a.iX - 13, a.iY - 9) };
    p.Lines(fr, 5, fc, 2);
    if (iFill) p.Rect(a.iX - 9, a.iY - 5, a.iX + 10, a.iY + 6, fc);
    else p.RRect(a.iX - 6, a.iY - 4, a.iX + 7, a.iY + 5, 2, fc);
    TPoint o = iBtn[EBtnRotate].Center();
    Corners(p, o.iX, o.iY, ETrue, iDown == EBtnRotate ? KUiAcc : KUiFg);
}

void CVideoScreen::PaintControls(TBool aVideo) const
{
    CFbsBitGc& gc = iCanvas->Gc();
    TUiPainter p(gc, *iFonts, 360);
    p.SetTarget(iCanvas->Bitmap());
    if (iFull) PaintFull(p, aVideo);
    else PaintDocked(p, aVideo);
}

void CVideoScreen::Draw(const TRect& /*aRect*/) const
{
    CWindowGc& gc = SystemGc();
    TRect all(Rect());
    if (!iCanvas || !iFonts) {
        gc.SetPenStyle(CGraphicsContext::ENullPen);
        gc.SetBrushStyle(CGraphicsContext::ESolidBrush);
        gc.SetBrushColor(KBg);
        gc.DrawRect(all);
        return;
    }
    PaintControls(Video());
    TRect v = VisibleVideo();
    if (v.IsEmpty()) {
        gc.BitBlt(TPoint(0, 0), iCanvas->Bitmap());
        return;
    }
    // everything but the video itself: the player draws there
    const CFbsBitmap* b = iCanvas->Bitmap();
    TRect parts[4] = {
        TRect(all.iTl.iX, all.iTl.iY, all.iBr.iX, v.iTl.iY),
        TRect(all.iTl.iX, v.iBr.iY, all.iBr.iX, all.iBr.iY),
        TRect(all.iTl.iX, v.iTl.iY, v.iTl.iX, v.iBr.iY),
        TRect(v.iBr.iX, v.iTl.iY, all.iBr.iX, v.iBr.iY) };
    for (TInt i = 0; i < 4; i++)
        if (!parts[i].IsEmpty()) gc.BitBlt(parts[i].iTl, b, parts[i]);
}
