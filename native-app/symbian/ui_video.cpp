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
const TInt KTopH = 56;              // top bar: back, title, rotate, share
const TInt KBotH = 124;             // bottom bar: times + seek bar, then the buttons
const TUint32 KVBar = 0x0A0A0A;
const TUint32 KVTrack = 0x48484A;
const TInt64 KDoubleTapUs = 350000;

CVideoScreen* CVideoScreen::NewL(MVideoScreenObserver& aObs)
{
    CVideoScreen* s = new (ELeave) CVideoScreen(aObs);
    CleanupStack::PushL(s);
    s->ConstructL();
    CleanupStack::Pop(s);
    return s;
}

CVideoScreen::CVideoScreen(MVideoScreenObserver& aObs)
    : iObs(aObs), iVp(NULL), iTick(NULL), iState(EIdle), iShown(EFalse), iLandscape(EFalse),
      iUserTurned(EFalse), iFill(EFalse), iMuted(EFalse), iVolTicks(0), iLastTapUs(0),
      iCanvas(NULL), iFonts(NULL), iBars(ETrue),
      iBarsTicks(0), iStartMs(0), iPosMs(0), iDurMs(0), iVolStep(5), iPermille(-1), iDown(EBtnNone),
      iSeeking(EFalse), iSeekMs(0), iBaseMs(0), iTotalMs(0), iLastWin(ETrue), iStream(EFalse)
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
    DrawDeferred();
}

void CVideoScreen::Hide()
{
    if (!iShown) return;
    CloseVideo();
    iState = EIdle;
    iTick->Cancel();
    if (iLandscape) SetLandscape(EFalse);
    iUserTurned = EFalse;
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

void CVideoScreen::SetLandscape(TBool aOn)
{
    if (aOn == iLandscape) return;
    iLandscape = aOn;
    CAknAppUi* ui = static_cast<CAknAppUi*>(iEikonEnv->EikAppUi());
    TRAPD(err, ui->SetOrientationL(aOn ? CAknAppUiBase::EAppUiOrientationLandscape
                                       : CAknAppUiBase::EAppUiOrientationPortrait));
    LogF("video: %s (%d)", aOn ? "landscape" : "portrait", err);
    if (err != KErrNone) iLandscape = !aOn;
    ShowBars(ETrue);
    SetExtentToWholeScreen();       // SizeChanged lays out and places the video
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
    // like the phone's player: a landscape video turns the screen, a portrait one keeps it
    if (!iUserTurned && iFrame.iWidth > 0 && iFrame.iHeight > 0)
        SetLandscape(iFrame.iWidth > iFrame.iHeight);
    PlaceVideo();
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
    // the same overlay layout in both orientations
    iVideoArea = TRect(0, 0, w, h);
    iTopBar = TRect(0, 0, w, KTopH);
    iBottomBar = TRect(0, h - KBotH, w, h);
    iSeek = TRect(80, h - KBotH + 4, w - 80, h - KBotH + 52);
    for (TInt i = 0; i < EBtnCount; i++) iBtn[i] = TRect();
    iBtn[EBtnBack] = TRect(0, 0, 60, KTopH);
    iBtn[EBtnMenu] = TRect(w - 60, 0, w, KTopH);
    iBtn[EBtnRotate] = TRect(w - 120, 0, w - 60, KTopH);
    TInt by = h - 68, cx = w / 2;
    iBtn[EBtnPlay] = TRect(cx - 40, by, cx + 40, by + 64);
    iBtn[EBtnNext] = TRect(cx + 56, by, cx + 124, by + 64);
    iBtn[EBtnMute] = TRect(8, by, 76, by + 64);
    iBtn[EBtnAspect] = TRect(w - 76, by, w - 8, by + 64);
    // the frame in the screen: whole (fit) or filling it (zoom), aspect kept
    iVideoRect = iVideoArea;
    if (iFrame.iWidth > 0 && iFrame.iHeight > 0) {
        TInt aw = iVideoArea.Width(), ah = iVideoArea.Height();
        TInt fw = aw, fh = (TInt)((TInt64)aw * iFrame.iHeight / iFrame.iWidth);
        if (iFill ? fh < ah : fh > ah) { fh = ah; fw = (TInt)((TInt64)ah * iFrame.iWidth / iFrame.iHeight); }
        TPoint tl(iVideoArea.iTl.iX + (aw - fw) / 2, iVideoArea.iTl.iY + (ah - fh) / 2);
        iVideoRect = TRect(tl, TSize(fw, fh));
    }
}

void CVideoScreen::PlaceVideo()
{
    if (!iVp || iState < EReady) return;
    Layout();
    TPoint off = PositionRelativeToScreen();
    TRect win(iVideoRect);
    win.Move(off);
    TRect clip(win);
    TRect screen(iVideoArea);
    screen.Move(off);
    clip.Intersection(screen);                  // zoomed: the picture is larger than the screen
    if (iBars) {
        // keep the bars free: the video is clipped to the band between them
        TRect band(0, iTopBar.iBr.iY, Size().iWidth, iBottomBar.iTl.iY);
        band.Move(off);
        clip.Intersection(band);
    }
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
    if (aOn == iBars) return;
    iBars = aOn;
    PlaceVideo();
    DrawDeferred();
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
    if (iBars && iState == EPlaying && !iSeeking && iDown == EBtnNone && iVolTicks == 0) {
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
    r.Grow(40, 8);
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
        iDown = HitButton(pt);
        if (iDown == EBtnNone && HitSeek(pt) && (iVp || iStream)) {
            iSeeking = ETrue;
            iSeekMs = SeekMsAt(pt.iX);
        }
        iBarsTicks = KBarsTicks;
        DrawDeferred();
        break;
    case TPointerEvent::EDrag:
        if (iSeeking) { iSeekMs = SeekMsAt(pt.iX); DrawDeferred(); }
        break;
    case TPointerEvent::EButton1Up:
        if (iSeeking) {
            iSeeking = EFalse;
            iSeekMs = SeekMsAt(pt.iX);
            SeekTo(iSeekMs);
            DrawDeferred();
        } else if (iDown != EBtnNone) {
            TInt b = iDown;
            iDown = EBtnNone;
            DrawDeferred();
            if (HitButton(pt) == b) Press(b);
        } else {
            TTime now;
            now.UniversalTime();
            TInt64 us = now.Int64();
            TBool onBar = iBars && (iTopBar.Contains(pt) || iBottomBar.Contains(pt));
            if (!onBar && iLastTapUs && us - iLastTapUs < KDoubleTapUs) {
                // double tap: whole picture <-> fill the screen (the first tap's
                // show/hide of the bars is undone)
                iLastTapUs = 0;
                iFill = !iFill;
                ShowBars(!iBars);
                PlaceVideo();
                DrawDeferred();
            } else if (!onBar) {
                iLastTapUs = us;
                ShowBars(!iBars);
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

void CVideoScreen::Press(TInt aBtn)
{
    switch (aBtn) {
    case EBtnBack: iObs.VideoBack(); break;
    case EBtnPlay: TogglePlay(); break;
    case EBtnNext: iObs.VideoNext(); break;
    case EBtnRotate: iUserTurned = ETrue; SetLandscape(!iLandscape); break;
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
        iObs.VideoBack();
        break;
    case EKeyDevice3:
        TogglePlay();
        ShowBars(ETrue);
        break;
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

void CVideoScreen::PaintControls(TBool aVideo) const
{
    CFbsBitGc& gc = iCanvas->Gc();
    TUiPainter p(gc, *iFonts, 360);
    p.SetTarget(iCanvas->Bitmap());
    TInt w = Size().iWidth, h = Size().iHeight;
    TInt dur = TotalMs();
    if (!aVideo) {
        // nothing playing yet (or it failed): a calm black screen with the note
        p.Rect(0, 0, w, h, 0x000000);
        TInt cy = h / 2;
        if (iMsg.Length()) {
            TUint32 col = iState == EFailed ? KUiErr : KUiSub;
            TInt lines = p.Wrap(iMsg, 24, 0, w - 48, 15, col, 3, EFalse, 0, EFalse);
            p.Wrap(iMsg, 24, cy - lines * 20 / 2, w - 48, 15, col, 3, EFalse, 0, ETrue);
        } else if (iState == EOpening || iState == EFetching) {
            p.Ring(w / 2, cy, 18, 0x3A3A3C, 3);          // a quiet spinner-like ring
        }
        if (iPermille >= 0) {
            TInt x0 = 60, x1 = w - 60;
            p.RRect(x0, cy + 30, x1, cy + 34, 2, KVTrack);
            p.RRect(x0, cy + 30, x0 + (x1 - x0) * Min(iPermille, 1000) / 1000, cy + 34, 2, KUiAcc);
        }
    }
    if (!iBars && aVideo) return;
    // top bar
    p.Rect(0, 0, w, KTopH, KVBar);
    p.Icon(EIcBack, 30, KTopH / 2, 22, iDown == EBtnBack ? KUiAcc : KUiFg);
    p.Icon(EIcRotate, w - 90, KTopH / 2, 24, iDown == EBtnRotate ? KUiAcc : KUiFg);
    p.Icon(EIcShare, w - 30, KTopH / 2, 22, iDown == EBtnMenu ? KUiAcc : KUiFg);
    TInt tx = 64, tw = w - 120 - tx - 8;
    if (iVolTicks > 0) {
        // volume: speaker and ten steps
        Speaker(p, tx + 14, KTopH / 2, !iMuted, iVolStep, KUiFg);
        TInt x = tx + 40;
        for (TInt i = 0; i < 10; i++) {
            TInt bh = 6 + i * 2;
            p.RRect(x + i * 12, KTopH / 2 + 11 - bh, x + i * 12 + 8, KTopH / 2 + 11, 2,
                    (!iMuted && i < iVolStep) ? KUiFg : KVTrack);
        }
    } else {
        p.TextFit(tx, 8, iTitle, KUiFg, 17, tw, ETrue);
        const TDesC& sub = (aVideo && iMsg.Length()) ? static_cast<const TDesC&>(iMsg) : static_cast<const TDesC&>(iSub);
        p.TextFit(tx, 31, sub, (aVideo && iMsg.Length() && iState == EFailed) ? KUiErr : KUiSub, 13, tw);
    }
    // bottom bar
    TInt by = h - KBotH;
    p.Rect(0, by, w, h, KVBar);
    if (dur > 0) {
        TInt pos = iSeeking ? iSeekMs : iBaseMs + iPosMs;
        pos = Max(0, Min(pos, dur));
        TInt ty = iSeek.Center().iY;
        TInt x0 = iSeek.iTl.iX, x1 = iSeek.iBr.iX;
        TInt xp = x0 + (TInt)((TInt64)(x1 - x0) * pos / dur);
        p.RRect(x0, ty - 2, x1, ty + 2, 2, KVTrack);
        if (xp > x0 + 1) p.RRect(x0, ty - 2, xp, ty + 2, 2, KUiAcc);
        p.Circle(xp, ty, iSeeking ? 10 : 7, KUiFg);
        TBuf<20> a, b;
        Time(pos, a);
        Time(dur, b);
        p.Text(12, ty - 9, a, KUiFg, 14);
        p.Text(w - 12 - p.Width(b, 14), ty - 9, b, KUiSub, 14);
    }
    // buttons: mute, play / pause (large), next, fit / fill
    TPoint c = iBtn[EBtnPlay].Center();
    TUint32 pc = iDown == EBtnPlay ? KUiAcc : KUiFg;
    p.Ring(c.iX, c.iY, 26, pc, 2);
    if (iState == EPlaying) p.Icon(EIcPause, c.iX, c.iY, 22, pc);
    else p.Icon(EIcPlay, c.iX + 2, c.iY, 22, pc);
    TPoint n = iBtn[EBtnNext].Center();
    p.Icon(EIcNext, n.iX, n.iY, 20, iDown == EBtnNext ? KUiAcc : KUiFg);
    TPoint m = iBtn[EBtnMute].Center();
    Speaker(p, m.iX, m.iY, !iMuted, iVolStep, iDown == EBtnMute ? KUiAcc : KUiFg);
    TPoint f = iBtn[EBtnAspect].Center();
    TUint32 fc = iDown == EBtnAspect ? KUiAcc : KUiFg;
    // a frame; inside it the picture fills it (zoom on) or sits in it (whole picture)
    TPoint fr[5] = { TPoint(f.iX - 13, f.iY - 9), TPoint(f.iX + 13, f.iY - 9), TPoint(f.iX + 13, f.iY + 9),
                     TPoint(f.iX - 13, f.iY + 9), TPoint(f.iX - 13, f.iY - 9) };
    p.Lines(fr, 5, fc, 2);
    if (iFill) p.Rect(f.iX - 9, f.iY - 5, f.iX + 10, f.iY + 6, fc);
    else p.RRect(f.iX - 6, f.iY - 4, f.iX + 7, f.iY + 5, 2, fc);
}

void CVideoScreen::Draw(const TRect& /*aRect*/) const
{
    CWindowGc& gc = SystemGc();
    TRect all(Rect());
    TBool video = Video();
    if (!iCanvas || !iFonts) {
        gc.SetPenStyle(CGraphicsContext::ENullPen);
        gc.SetBrushStyle(CGraphicsContext::ESolidBrush);
        gc.SetBrushColor(KBg);
        gc.DrawRect(all);
        return;
    }
    PaintControls(video);
    if (!video) {
        gc.BitBlt(TPoint(0, 0), iCanvas->Bitmap());
        return;
    }
    // black round the visible part of the video only: the player draws inside it
    TRect v(iVideoRect);
    v.Intersection(all);
    if (iBars) {
        TRect band(0, iTopBar.iBr.iY, all.iBr.iX, iBottomBar.iTl.iY);
        v.Intersection(band);
    }
    gc.SetPenStyle(CGraphicsContext::ENullPen);
    gc.SetBrushStyle(CGraphicsContext::ESolidBrush);
    gc.SetBrushColor(KBg);
    gc.DrawRect(TRect(all.iTl.iX, all.iTl.iY, all.iBr.iX, v.iTl.iY));
    gc.DrawRect(TRect(all.iTl.iX, v.iBr.iY, all.iBr.iX, all.iBr.iY));
    gc.DrawRect(TRect(all.iTl.iX, v.iTl.iY, v.iTl.iX, v.iBr.iY));
    gc.DrawRect(TRect(v.iBr.iX, v.iTl.iY, all.iBr.iX, v.iBr.iY));
    if (iBars) {
        gc.BitBlt(iTopBar.iTl, iCanvas->Bitmap(), iTopBar);
        gc.BitBlt(iBottomBar.iTl, iCanvas->Bitmap(), iBottomBar);
    }
}
