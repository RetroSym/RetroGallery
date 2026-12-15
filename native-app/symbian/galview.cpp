// galview: see galview.h
#include <coemain.h>
#include <eikenv.h>
#include <eikappui.h>
#include <e32keys.h>
#include <aknquerydialog.h>
#include <sendui.h>
#include <cmessagedata.h>
#include <sendomfragment.h>
#include <senduiconsts.h>
#include <retrogallery.rsg>
#include "galview.h"
#include "screens.h"
#include "ui_log.h"
#include "bmputil.h"

using namespace gl;

const TInt KFramePeriodUs = 16667;
const TInt KTransUs = 300000;
const TInt KSheetUs = 260000;
_LIT(KTabPhotos, "Photos");
_LIT(KTabFav, "Favourites");
_LIT(KTabAlbums, "Albums");
_LIT(KCancel, "Cancel");

// ------------------------------------------------------------------ life
CGalView* CGalView::NewL(CGallery& aGal)
    {
    CGalView* self = new (ELeave) CGalView(aGal);
    CleanupStack::PushL(self);
    self->ConstructL();
    CleanupStack::Pop(self);
    return self;
    }

CGalView::CGalView(CGallery& aGal) : iGal(aGal), iTabPressed(-1), iSheetPressed(-1)
    {
    }

void CGalView::ConstructL()
    {
    CreateWindowL();
    CWsScreenDevice* sd = CCoeEnv::Static()->ScreenDevice();
    iSize = sd->SizeInPixels();
    iMode = EColor16MU;
    UiLog(_L("view: screen %dx%d mode %d"), iSize.iWidth, iSize.iHeight, sd->DisplayMode());
    EnableDragEvents();
    Window().SetPointerGrab(ETrue);
    if (iGal.Setting(_L8("multitouch"), 1)) iTouch.Enable(Window());
    iFontCanvas = CUiCanvas::NewL(TSize(4, 4), iMode);
    iFonts = CUiFonts::NewL(iFontCanvas->Device());
    CreateBuffersL();
    iThumbs = CThumbs::NewL(iGal, *this);
    iPhotos = CPhotoLoader::NewL(iGal, *this, iSize);
    iTimer = CFrameTimer::NewL(*this, KFramePeriodUs);
    iIdle = CIdle::NewL(CActive::EPriorityIdle);
    iToastTimer = CPeriodic::NewL(CActive::EPriorityStandard);
    iRoots[ETabPhotos] = NewGridScreenL(*this, KAlbumAll, ETrue);
    iRoots[ETabFavourites] = NewGridScreenL(*this, KAlbumFavourites, ETrue);
    iRoots[ETabAlbums] = NewAlbumsScreenL(*this);
    iGal.SetObserver(this);
    SetExtentToWholeScreen();
    ActivateL();
    iRoots[iTab]->Activated();
    Redraw();
    }

CGalView::~CGalView()
    {
    iGal.SetObserver(NULL);
    if (iTimer) iTimer->Stop();
    delete iTimer;
    delete iIdle;
    delete iToastTimer;
    iStack.ResetAndDestroy();
    delete iLeaving;
    for (TInt i = 0; i < 3; i++) delete iRoots[i];
    delete iPhotos;
    delete iThumbs;
    delete iToast;
    delete iBack;
    delete iSnap;
    delete iWhite;
    delete iBlack;
    delete iMask;
    delete iFonts;
    delete iFontCanvas;
    }

void CGalView::CreateBuffersL()
    {
    delete iBack; iBack = NULL;
    delete iSnap; iSnap = NULL;
    delete iWhite; iWhite = NULL;
    delete iBlack; iBlack = NULL;
    delete iMask; iMask = NULL;
    iBack = CUiCanvas::NewL(iSize, iMode, ETrue);
    iSnap = CUiCanvas::NewL(iSize, iMode);
    iWhite = CUiCanvas::NewL(iSize, iMode);
    iWhite->Gc().SetBrushColor(KRgbWhite);
    iWhite->Gc().Clear();
    iBlack = CUiCanvas::NewL(iSize, iMode);
    iBlack->Gc().SetBrushColor(KRgbBlack);
    iBlack->Gc().Clear();
    iMask = CUiCanvas::NewL(iSize, EGray256);
    iMaskLevel = -1;
    }

TInt64 CGalView::Now() const { return UiNowUs(); }

CGalScreen* CGalView::Active()
    {
    if (iStack.Count()) return iStack[iStack.Count() - 1];
    return iRoots[iTab];
    }

// ------------------------------------------------------------------ navigation
void CGalView::Snapshot()
    {
    iSnap->Gc().BitBlt(TPoint(0, 0), iBack->Bitmap());
    }

void CGalView::StartTransition(TInt aTrans, TBool aBack)
    {
    iTrans = aTrans;
    iTransBack = aBack;
    if (aTrans != ETransNone) iTransAnim.Start(Now(), aTrans == ETransFade ? 220000 : KTransUs);
    Redraw();
    }

void CGalView::FinishTransition()
    {
    iTrans = ETransNone;
    iTransAnim.Stop();
    delete iLeaving;
    iLeaving = NULL;
    }

void CGalView::Push(CGalScreen* aScreen, TInt aTrans)
    {
    if (iTrans != ETransNone) FinishTransition();
    Snapshot();
    Active()->Deactivated();
    if (iStack.Append(aScreen) != KErrNone) { delete aScreen; Active()->Activated(); return; }
    aScreen->Activated();
    StartTransition(aTrans, EFalse);
    }

void CGalView::Pop(TInt aTrans)
    {
    if (!iStack.Count()) return;
    if (iTrans != ETransNone) FinishTransition();
    Snapshot();
    CGalScreen* top = iStack[iStack.Count() - 1];
    iStack.Remove(iStack.Count() - 1);
    top->Deactivated();
    iLeaving = top;              // deleted when the transition ends (it may own bitmaps on screen)
    Active()->Activated();
    StartTransition(aTrans, ETrue);
    if (aTrans == ETransNone) FinishTransition();
    }

void CGalView::SetTab(TInt aTab)
    {
    if (aTab < 0 || aTab > 2) return;
    if (aTab == iTab && !iStack.Count()) return;
    Active()->Deactivated();
    iStack.ResetAndDestroy();
    iTab = aTab;
    iRoots[iTab]->Activated();
    Redraw();
    }

void CGalView::Exit()
    {
    CEikonEnv::Static()->EikAppUi()->HandleCommandL(EEikCmdExit);
    }

// ------------------------------------------------------------------ toast / sheet
void CGalView::Toast(const TDesC& aText)
    {
    delete iToast;
    iToast = aText.Alloc();
    iToastUntil = Now() + 2500000;
    iToastTimer->Cancel();
    iToastTimer->Start(2600000, 2600000, TCallBack(ToastCb, this));
    Redraw();
    }

TInt CGalView::ToastCb(TAny* aSelf)
    {
    CGalView* v = static_cast<CGalView*>(aSelf);
    v->iToastTimer->Cancel();
    v->Redraw();
    return 0;
    }

void CGalView::Sheet(CGalScreen* aOwner, TInt aId, const TDesC& aTitle, const TDesC* const* aOptions,
                     TInt aN, TUint aDanger)
    {
    iSheetOwner = aOwner;
    iSheetId = aId;
    iSheetTitle.Copy(aTitle.Left(iSheetTitle.MaxLength()));
    iSheetN = Min(aN, 8);
    for (TInt i = 0; i < iSheetN; i++) iSheetOpt[i].Copy(aOptions[i]->Left(40));
    iSheetDanger = aDanger;
    iSheetPressed = -1;
    iSheetClosing = EFalse;
    iSheetAnim.Start(Now(), KSheetUs);
    Redraw();
    }

void CGalView::CloseSheet(TInt aChoice)
    {
    iSheetClosing = ETrue;
    iSheetChoice = aChoice;
    iSheetAnim.Start(Now(), 200000);
    Redraw();
    }

// layout: rows of U(54) in a card, a Cancel card below, margins U(8)
void CGalView::RenderSheet(TUiPainter& aP, TInt64 aNow)
    {
    TInt p = iSheetAnim.Value(aNow);
    if (iSheetClosing) p = 1000 - p;
    TInt rowH = U(54);
    TInt titleH = iSheetTitle.Length() ? U(44) : 0;
    TInt cardH = titleH + rowH * iSheetN;
    TInt total = cardH + U(8) + rowH + U(12);
    DimBack(110 * p / 1000);
    TInt y0 = H() - total * p / 1000;
    TInt x1 = U(8), x2 = W() - U(8);
    aP.RRect(x1, y0, x2, y0 + cardH, U(14), 0x2C2C2E);
    TInt y = y0;
    if (titleH)
        {
        aP.TextCentre(W() / 2, y + U(14), iSheetTitle, KUiSub, U(13));
        aP.Rect(x1, y + titleH - 1, x2, y + titleH, 0x3A3A3C);
        y += titleH;
        }
    for (TInt i = 0; i < iSheetN; i++)
        {
        if (iSheetPressed == i) aP.Rect(x1, y, x2, y + rowH, 0x3A3A3C);
        TUint32 col = (iSheetDanger & (1u << i)) ? KUiErr : KUiAcc;
        aP.TextCentre(W() / 2, y + (rowH - U(18)) / 2, iSheetOpt[i], col, U(18));
        if (i < iSheetN - 1) aP.Rect(x1, y + rowH - 1, x2, y + rowH, 0x3A3A3C);
        y += rowH;
        }
    y = y0 + cardH + U(8);
    aP.RRect(x1, y, x2, y + rowH, U(14), iSheetPressed == 99 ? 0x3A3A3C : 0x2C2C2E);
    aP.TextCentre(W() / 2, y + (rowH - U(18)) / 2, KCancel, KUiAcc, U(18), ETrue);
    }

void CGalView::SheetTouch(TInt aType, const TPoint& aPt)
    {
    if (iSheetClosing) return;
    TInt rowH = U(54);
    TInt titleH = iSheetTitle.Length() ? U(44) : 0;
    TInt cardH = titleH + rowH * iSheetN;
    TInt total = cardH + U(8) + rowH + U(12);
    TInt y0 = H() - total;
    TInt hit = -2;                               // -2 outside (cancel), 99 cancel button
    if (aPt.iX >= U(8) && aPt.iX < W() - U(8))
        {
        if (aPt.iY >= y0 + titleH && aPt.iY < y0 + cardH) hit = (aPt.iY - y0 - titleH) / rowH;
        else if (aPt.iY >= y0 + cardH + U(8) && aPt.iY < y0 + cardH + U(8) + rowH) hit = 99;
        else if (aPt.iY >= y0) hit = -1;         // the title: nothing
        }
    if (aType == ETouchDown || aType == ETouchMove)
        {
        TInt pr = hit >= 0 ? hit : -1;
        if (pr != iSheetPressed) { iSheetPressed = pr; Redraw(); }
        }
    else
        {
        iSheetPressed = -1;
        if (hit == 99 || hit == -2) CloseSheet(-1);
        else if (hit >= 0 && hit < iSheetN) CloseSheet(hit);
        else Redraw();
        }
    }

// ------------------------------------------------------------------ text query, share
TBool CGalView::AskTextL(const TDesC& aPrompt, TDes& aText)
    {
    CAknTextQueryDialog* dlg = CAknTextQueryDialog::NewL(aText);
    dlg->PrepareLC(R_RG_TEXT_QUERY);
    dlg->SetPromptL(aPrompt);
    TBool ok = dlg->RunLD() != 0;
    DrawNow();
    Redraw();
    return ok;
    }

void CGalView::ShareL(const RPointerArray<HBufC>& aPaths)
    {
    if (!aPaths.Count()) return;
    CSendUi* send = CSendUi::NewLC();
    CMessageData* data = CMessageData::NewLC();
    for (TInt i = 0; i < aPaths.Count(); i++) data->AppendAttachmentL(*aPaths[i]);
    TSendingCapabilities caps(0, 0, TSendingCapabilities::ESupportsAttachments);
    send->ShowQueryAndSendL(data, caps);
    CleanupStack::PopAndDestroy(2, send);
    Redraw();
    }

// ------------------------------------------------------------------ helpers
void CGalView::Veil(CFbsBitGc& aGc, const TRect& aBox, TBool aWhite)
    {
    TRect b = aBox;
    b.Intersection(TRect(iSize));
    if (b.IsEmpty()) return;
    if (iMaskLevel != 0x38)
        {
        iMask->Gc().SetBrushColor(TRgb::Gray256(0x38));
        iMask->Gc().Clear();
        iMaskLevel = 0x38;
        }
    aGc.BitBltMasked(b.iTl, aWhite ? iWhite->Bitmap() : iBlack->Bitmap(), TRect(b.Size()), iMask->Bitmap(), EFalse);
    }

// darkens the whole back buffer in place (what the sheet slides over). Done on the
// pixels, not through a mask blit, so the picture under the sheet always stays visible.
void CGalView::DimBack(TInt aLevel)
    {
    if (aLevel <= 0) return;
    if (aLevel > 255) aLevel = 255;
    CFbsBitmap* bmp = iBack->Bitmap();
    TInt keep = 255 - aLevel;
    TSize sz = bmp->SizeInPixels();
    TBmpLock lock(*bmp);
    gl::Image im = BmpImage(*bmp);
    if (!im.px) return;
    for (TInt y = 0; y < im.h && y < sz.iHeight; y++)
        {
        gl::u32* r = im.px + y * im.stride;
        for (TInt x = 0; x < im.w; x++)
            {
            gl::u32 q = r[x];
            gl::u32 rr = ((q >> 16) & 0xFF) * keep >> 8;
            gl::u32 gg = ((q >> 8) & 0xFF) * keep >> 8;
            gl::u32 bb = (q & 0xFF) * keep >> 8;
            r[x] = (rr << 16) | (gg << 8) | bb;
            }
        }
    }

void CGalView::Dim(CFbsBitGc& aGc, const TRect& aBox, TInt aLevel)
    {
    if (aLevel <= 0) return;
    if (aLevel > 255) aLevel = 255;
    TRect b = aBox;
    b.Intersection(TRect(iSize));
    if (b.IsEmpty()) return;
    if (iMaskLevel != aLevel)
        {
        iMask->Gc().SetBrushColor(TRgb::Gray256(aLevel));
        iMask->Gc().Clear();
        iMaskLevel = aLevel;
        }
    aGc.BitBltMasked(b.iTl, iBlack->Bitmap(), TRect(b.Size()), iMask->Bitmap(), EFalse);
    }

void CGalView::DrawThumb(TUiPainter& aP, TInt aItem, TInt x, TInt y, TInt aW, TInt aH, TBool aFetch, TBool aOwnSize)
    {
    // covers and the strip are made smoothly at their own size from the disk
    // record; until that exists the grid bitmap stands in for a frame or two
    CFbsBitmap* b = NULL;
    TInt side = Max(aW, aH);
    if (aOwnSize && side != iThumbs->CellSize()) b = iThumbs->GetSized(aItem, side, aFetch);
    if (!b) b = iThumbs->Get(aItem, aFetch);
    if (b)
        {
        TSize s = b->SizeInPixels();
        if (s.iWidth == aW && s.iHeight == aH) aP.Gc().BitBlt(TPoint(x, y), b);
        else if (s.iWidth >= aW && s.iHeight >= aH)
            aP.Gc().BitBlt(TPoint(x, y), b, TRect(TPoint((s.iWidth - aW) / 2, (s.iHeight - aH) / 2), TSize(aW, aH)));
        else aP.Gc().DrawBitmap(TRect(TPoint(x, y), TSize(aW, aH)), b);
        return;
        }
    aP.Rect(x, y, x + aW, y + aH, KUiCell);
    if (aItem >= 0 && aItem < iGal.Lib().count() && iGal.Lib().item(aItem).kind == kVideo)
        aP.Icon(EIcVideo, x + aW / 2, y + aH / 2, Min(aW, aH) / 3, KUiDim);
    else if (iThumbs->Failed(aItem))
        aP.Icon(EIcPhotos, x + aW / 2, y + aH / 2, Min(aW, aH) / 3, KUiDim);
    }

void CGalView::TopBar(TUiPainter& aP, const TDesC& aTitle, TBool aBack, const TDesC& aRight)
    {
    TInt h = U(52);
    aP.Rect(0, 0, W(), h, KUiBar);
    if (aBack) aP.Icon(EIcBack, U(24), h / 2, U(22), KUiAcc);
    TInt tx = aBack ? U(48) : U(16);
    TInt rw = aRight.Length() ? aP.Width(aRight, U(16)) + U(24) : 0;
    aP.TextFit(tx, (h - U(19)) / 2, aTitle, KUiFg, U(19), W() - tx - rw - U(8), ETrue);
    if (aRight.Length()) aP.Text(W() - rw + U(8), (h - U(16)) / 2, aRight, KUiAcc, U(16));
    aP.Rect(0, h - 1, W(), h, KUiLine);
    }

TBool CGalView::TopBarHit(const TPoint& aPt, TInt& aWhich) const
    {
    if (aPt.iY >= U(52)) return EFalse;
    if (aPt.iX < U(56)) { aWhich = 0; return ETrue; }
    if (aPt.iX > W() - U(110)) { aWhich = 1; return ETrue; }
    aWhich = -1;
    return ETrue;
    }

// ------------------------------------------------------------------ drawing
void CGalView::RenderTabs(TUiPainter& aP, TInt aY)
    {
    TInt h = TabBarH();
    aP.Rect(0, aY, W(), aY + h, KUiBar);
    aP.Rect(0, aY, W(), aY + 1, KUiLine);
    const TDesC* names[3] = { &KTabPhotos, &KTabFav, &KTabAlbums };
    TInt icons[3] = { EIcPhotos, EIcHeart, EIcAlbums };
    TInt tw = W() / 3;
    for (TInt i = 0; i < 3; i++)
        {
        TUint32 col = i == iTab ? KUiAcc : KUiDim;
        TInt cx = tw * i + tw / 2;
        if (i == iTabPressed) aP.Rect(tw * i, aY + 1, tw * (i + 1), aY + h, 0x1C1C1E);
        aP.Icon(i == ETabFavourites && i == iTab ? EIcHeartOn : icons[i], cx, aY + U(20), U(22), col);
        aP.TextCentre(cx, aY + U(36), *names[i], col, U(11));
        }
    }

void CGalView::RenderScreen(CGalScreen* aS, TUiPainter& aP, TInt aX)
    {
    aP.SetOrigin(TPoint(aX, 0));
    aP.SetClip(TRect(TPoint(0, 0), iSize));
    aS->Draw(aP);
    if (aS->Tabs()) RenderTabs(aP, H() - TabBarH());
    aP.NoClip();
    aP.SetOrigin(TPoint(0, 0));
    }

void CGalView::Render()
    {
    CFbsBitGc& gc = iBack->Gc();
    TUiPainter p(gc, *iFonts, W());
    p.SetTarget(iBack->Bitmap());          // smooth edges on shapes and icons
    TInt64 now = Now();
    CGalScreen* s = Active();
    if (iTrans != ETransNone)
        {
        TInt t = iTransAnim.Value(now);
        if (iTrans == ETransFade)
            {
            RenderScreen(s, p, 0);
            // the old screen fades out over the new one
            TInt lvl = 255 * (1000 - t) / 1000;
            if (lvl > 0)
                {
                if (iMaskLevel != lvl)
                    {
                    iMask->Gc().SetBrushColor(TRgb::Gray256(lvl));
                    iMask->Gc().Clear();
                    iMaskLevel = lvl;
                    }
                gc.BitBltMasked(TPoint(0, 0), iSnap->Bitmap(), TRect(iSize), iMask->Bitmap(), EFalse);
                }
            }
        else if (!iTransBack)
            {
            // new screen slides in from the right over the old one, which drifts left and dims
            TInt oldX = -W() * 3 * t / 10000;
            gc.BitBlt(TPoint(oldX, 0), iSnap->Bitmap());
            Dim(gc, TRect(iSize), 90 * t / 1000);
            RenderScreen(s, p, W() - W() * t / 1000);
            }
        else
            {
            TInt underX = -W() * 3 * (1000 - t) / 10000;
            RenderScreen(s, p, underX);
            if (underX + W() < W()) { gc.SetBrushColor(KRgbBlack); gc.Clear(TRect(underX + W(), 0, W(), H())); }
            Dim(gc, TRect(iSize), 90 * (1000 - t) / 1000);
            gc.BitBlt(TPoint(W() * t / 1000, 0), iSnap->Bitmap());
            }
        if (!iTransAnim.On()) FinishTransition();
        }
    else RenderScreen(s, p, 0);
    if (iSheetOwner) RenderSheet(p, now);
    if (iToast && now < iToastUntil)
        {
        TInt s13 = U(14);
        TBuf<100> t;
        p.Fit(*iToast, s13, W() - U(56), EFalse, t);
        TInt tw = p.Width(t, s13);
        TInt y = H() - U(130);
        p.RRect((W() - tw) / 2 - U(16), y, (W() + tw) / 2 + U(16), y + U(38), U(19), 0x3A3A3C);
        p.Text((W() - tw) / 2, y + U(11), t, KUiFg, s13);
        }
    }

void CGalView::Redraw()
    {
    iDirty = ETrue;
    if (iIdle && iIdle->IsActive()) iIdle->Cancel();
    if (iTimer && !iTimer->Running()) iTimer->Start();
    }

void CGalView::Frame()
    {
    HB_STAGE("frame");
    TInt64 now = Now();
    CGalScreen* s = Active();
    TBool anim = s->Animate(now);
    if (iTrans != ETransNone) anim = ETrue;
    if (iSheetOwner && iSheetAnim.On()) anim = ETrue;
    iThumbs->BeginFrame(s->Moving());
    if (iDirty || anim)
        {
        iDirty = EFalse;
        TInt64 t0 = UiNowUs();
        Render();
        DrawNow();
        gHbFrames++;
        TInt64 dt = UiNowUs() - t0;
        // stats every 2 s while moving
        if (!iStatStart) { iStatStart = now; iStatFrames = 0; iStatWorst = 0; }
        iStatFrames++;
        if (iLastFrame && now - iLastFrame > iStatWorst) iStatWorst = now - iLastFrame;
        iLastFrame = now;
        if (now - iStatStart > 2000000)
            {
            UiLog(_L("frames: %d in 2 s, worst gap %d ms, last render %d ms"), iStatFrames,
                  (TInt)(iStatWorst / 1000), (TInt)(dt / 1000));
            iStatStart = 0;
            }
        }
    // a closing sheet reports its choice when it has slid away
    if (iSheetOwner && iSheetClosing && !iSheetAnim.On())
        {
        CGalScreen* owner = iSheetOwner;
        iSheetOwner = NULL;
        iSheetClosing = EFalse;
        Redraw();
        owner->SheetChosen(iSheetId, iSheetChoice);
        return;
        }
    TBool busy = anim || s->Busy() || iDown[0] || iDown[1];
    if (!busy && !iDirty)
        {
        iTimer->Stop();
        iLastFrame = 0;
        iStatStart = 0;
        if (!iIdle->IsActive()) iIdle->Start(TCallBack(IdleCb, this));
        }
    }

TInt CGalView::IdleCb(TAny* aSelf)
    {
    CGalView* v = static_cast<CGalView*>(aSelf);
    TBool more = EFalse;
    TRAPD(err, more = v->Active()->Idle());
    if (err != KErrNone) more = EFalse;
    if (v->iDirty && !v->iTimer->Running()) v->iTimer->Start();
    return more;
    }

void CGalView::Draw(const TRect& /*aRect*/) const
    {
    CWindowGc& gc = SystemGc();
    if (iBack) gc.BitBlt(TPoint(0, 0), iBack->Bitmap());
    }

void CGalView::SizeChanged()
    {
    if (!iBack) return;
    TSize s = Size();
    if (s == iSize || s.iWidth == 0) return;
    iSize = s;
    TRAP_IGNORE(CreateBuffersL());
    iPhotos->ScreenChanged(iSize);
    Redraw();
    }

void CGalView::HandleResourceChange(TInt aType)
    {
    CCoeControl::HandleResourceChange(aType);
    if (aType == KEikDynamicLayoutVariantSwitch) SetExtentToWholeScreen();
    }

// ------------------------------------------------------------------ input
void CGalView::HandlePointerEventL(const TPointerEvent& aEvent)
    {
    HB_STAGE("pointer");
    TInt64 t = Now();
    TInt f = iTouch.PointerNumber(aEvent);
    if (f > 1) return;                  // a third finger: ignore
    TPoint pt = aEvent.iPosition;
    TInt type;
    switch (aEvent.iType)
        {
    case TPointerEvent::EButton1Down: type = ETouchDown; iDown[f] = ETrue; break;
    case TPointerEvent::EDrag: if (!iDown[f]) return; type = ETouchMove; break;
    case TPointerEvent::EButton1Up: if (!iDown[f]) return; type = ETouchUp; iDown[f] = EFalse; break;
    default: return;
        }
    Redraw();
    if (iTrans != ETransNone) return;            // no touch during a transition
    if (iSheetOwner)
        {
        if (f == 0) SheetTouch(type, pt);
        return;
        }
    CGalScreen* s = Active();
    // the tab bar under root screens
    if (f == 0 && s->Tabs())
        {
        TInt barY = H() - TabBarH();
        if (type == ETouchDown) iTabTouch = pt.iY >= barY;
        if (iTabTouch)
            {
            TInt tab = pt.iY >= barY ? pt.iX * 3 / W() : -1;
            if (type == ETouchUp)
                {
                iTabTouch = EFalse;
                iTabPressed = -1;
                if (tab >= 0)
                    {
                    if (tab == iTab) s->Back();          // tapping the tab again: scroll to the top
                    else SetTab(tab);
                    }
                }
            else iTabPressed = tab;
            return;
            }
        }
    s->Touch(f, type, pt, t);
    }

TKeyResponse CGalView::OfferKeyEventL(const TKeyEvent& aKey, TEventCode aType)
    {
    if (aType != EEventKeyDown) return EKeyWasNotConsumed;
    if (iSheetOwner) { CloseSheet(-1); return EKeyWasConsumed; }
    if (Active()->Key(aKey.iScanCode)) return EKeyWasConsumed;
    if (aKey.iScanCode == EStdKeyDevice1 || aKey.iScanCode == EStdKeyBackspace)
        {
        if (Active()->Back()) return EKeyWasConsumed;
        if (iStack.Count()) { Pop(); return EKeyWasConsumed; }
        if (iTab != ETabPhotos) { SetTab(ETabPhotos); return EKeyWasConsumed; }
        }
    return EKeyWasNotConsumed;
    }

// ------------------------------------------------------------------ model events
void CGalView::GalleryChanged(TInt aWhat)
    {
    if (aWhat & EGalLibrary) { iThumbs->LibraryChanged(); iPhotos->Clear(); }
    for (TInt i = 0; i < 3; i++) iRoots[i]->GalleryChanged(aWhat);
    for (TInt i = 0; i < iStack.Count(); i++) iStack[i]->GalleryChanged(aWhat);
    Redraw();
    }

void CGalView::ThumbReady(u64 aKey)
    {
    Active()->ThumbReady(aKey);
    Redraw();
    }

void CGalView::PhotoReady(TInt aItem, TInt aLevel)
    {
    Active()->PhotoReady(aItem, aLevel);
    Redraw();
    }

void CGalView::PhotoFailed(TInt aItem, TInt aErr)
    {
    Active()->PhotoFailed(aItem, aErr);
    Redraw();
    }
