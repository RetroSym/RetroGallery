// galview: the one full-screen control. Owns the back buffer (composed on the CPU,
// then one BitBlt to the window), the 60 Hz frame clock that runs only while something
// moves, the screens (three tab roots + a stack), slide / fade transitions, the action
// sheet, the toast, and routes one- and two-finger touch to the screen on top.
#ifndef RG_GALVIEW_H
#define RG_GALVIEW_H
#include <coecntrl.h>
#include "ui_gfx.h"
#include "galengine.h"
#include "gallery.h"
#include "thumbs.h"
#include "photoload.h"
#include "touch.h"

class CGalView;
class CIdle;
class CPeriodic;

enum TTouchType { ETouchDown = 0, ETouchMove, ETouchUp };

class CGalScreen : public CBase
    {
public:
    CGalScreen(CGalView& aView) : iView(aView) {}
    // draw the whole screen; the gc origin is the screen's top left (moves in transitions)
    virtual void Draw(TUiPainter& aP) = 0;
    virtual TBool Animate(TInt64 /*aNow*/) { return EFalse; }     // ETrue: more frames
    virtual void Touch(TInt aFinger, TInt aType, const TPoint& aPt, TInt64 aT) = 0;
    virtual TBool Key(TInt /*aScan*/) { return EFalse; }
    virtual void SheetChosen(TInt /*aSheet*/, TInt /*aOption*/) {}
    virtual void GalleryChanged(TInt /*aWhat*/) {}
    virtual void ThumbReady(gl::u64 /*aKey*/) {}
    virtual void PhotoReady(TInt /*aItem*/, TInt /*aLevel*/) {}
    virtual void PhotoFailed(TInt /*aItem*/, TInt /*aErr*/) {}
    virtual TBool Tabs() const { return EFalse; }            // the tab bar shows under it
    virtual TBool Busy() const { return EFalse; }            // a finger is down / it moves
    virtual TBool Moving() const { return EFalse; }          // scrolling fast: fewer disk reads
    virtual void Activated() {}
    virtual void Deactivated() {}
    virtual TBool Idle() { return EFalse; }                  // background work; ETrue: more
    virtual TBool Back() { return EFalse; }                  // ETrue: handled (closed a mode)
protected:
    CGalView& iView;
    };

enum TTransition { ETransNone = 0, ETransSlide, ETransFade };

class CGalView : public CCoeControl, public MFrameClient, public MGalleryObserver,
                 public MThumbObserver, public MPhotoObserver
    {
public:
    static CGalView* NewL(CGallery& aGal);
    ~CGalView();
    // ---- services for the screens
    TInt W() const { return iSize.iWidth; }
    TInt H() const { return iSize.iHeight; }
    TInt U(TInt v) const { return v * iSize.iWidth / 360; }
    CUiFonts& Fonts() { return *iFonts; }
    CGallery& Gal() { return iGal; }
    CThumbs& Thumbs() { return *iThumbs; }
    CPhotoLoader& Photos() { return *iPhotos; }
    TDisplayMode Mode() const { return iMode; }
    TBool MultiTouch() const { return iTouch.On(); }
    void Redraw();
    void Push(CGalScreen* aScreen, TInt aTrans = ETransSlide);    // takes ownership
    void Pop(TInt aTrans = ETransSlide);
    void SetTab(TInt aTab);
    TInt Tab() const { return iTab; }
    TInt TabBarH() const { return U(56); }
    void Toast(const TDesC& aText);
    // action sheet from the bottom; aDanger: bit i = option i is red. SheetChosen(aId, -1) = cancelled
    void Sheet(CGalScreen* aOwner, TInt aId, const TDesC& aTitle, const TDesC* const* aOptions,
               TInt aN, TUint aDanger = 0);
    TBool SheetOpen() const { return iSheetOwner != NULL; }
    // a text question (rename); ETrue when the user said OK
    TBool AskTextL(const TDesC& aPrompt, TDes& aText);
    // send files (Bluetooth, messaging, mail: the phone's own Share menu)
    void ShareL(const RPointerArray<HBufC>& aPaths);
    void Exit();
    // helpers
    void DimBack(TInt aLevel);                  // darken the back buffer in place
    void Veil(CFbsBitGc& aGc, const TRect& aBox, TBool aWhite = ETrue);   // pressed look / dim
    void Dim(CFbsBitGc& aGc, const TRect& aBox, TInt aLevel);             // black at aLevel/255
    // thumbnail or placeholder for a library item in a w x h cell
    void DrawThumb(TUiPainter& aP, TInt aItem, TInt x, TInt y, TInt aW, TInt aH, TBool aFetch = ETrue, TBool aOwnSize = EFalse);
    void TopBar(TUiPainter& aP, const TDesC& aTitle, TBool aBack, const TDesC& aRight);
    TBool TopBarHit(const TPoint& aPt, TInt& aWhich) const;   // 0 back, 1 right action
    TInt64 Now() const;
private:
    CGalView(CGallery& aGal);
    void ConstructL();
    CGalScreen* Active();
    void Draw(const TRect& aRect) const;
    void SizeChanged();
    void HandlePointerEventL(const TPointerEvent& aEvent);
    TKeyResponse OfferKeyEventL(const TKeyEvent& aKey, TEventCode aType);
    void HandleResourceChange(TInt aType);
    void Frame();
    void GalleryChanged(TInt aWhat);
    void ThumbReady(gl::u64 aKey);
    void PhotoReady(TInt aItem, TInt aLevel);
    void PhotoFailed(TInt aItem, TInt aErr);
    void Render();
    void RenderScreen(CGalScreen* aS, TUiPainter& aP, TInt aX);
    void RenderTabs(TUiPainter& aP, TInt aY);
    void RenderSheet(TUiPainter& aP, TInt64 aNow);
    void SheetTouch(TInt aType, const TPoint& aPt);
    void CloseSheet(TInt aChoice);
    void Snapshot();
    void CreateBuffersL();
    void StartTransition(TInt aTrans, TBool aBack);
    void FinishTransition();
    static TInt IdleCb(TAny* aSelf);
    static TInt ToastCb(TAny* aSelf);

    CGallery& iGal;
    TSize iSize;
    TDisplayMode iMode;
    CUiCanvas* iBack;
    CUiCanvas* iSnap;           // the screen we leave, during a transition
    CUiCanvas* iFontCanvas;
    CUiFonts* iFonts;
    CUiCanvas* iWhite;          // veil sources
    CUiCanvas* iBlack;
    CUiCanvas* iMask;           // EGray256, refilled for each level
    TInt iMaskLevel;
    CThumbs* iThumbs;
    CPhotoLoader* iPhotos;
    CFrameTimer* iTimer;
    CIdle* iIdle;
    CPeriodic* iToastTimer;
    TMultiTouch iTouch;
    CGalScreen* iRoots[3];
    TInt iTab;
    RPointerArray<CGalScreen> iStack;
    CGalScreen* iLeaving;        // popped screen, deleted when its transition ends
    TInt iTrans;
    TBool iTransBack;
    TAnim iTransAnim;
    // fingers
    TBool iDown[2];
    TBool iTabTouch;
    TInt iTabPressed;
    // sheet
    CGalScreen* iSheetOwner;
    TInt iSheetId;
    TBuf<64> iSheetTitle;
    TBuf<40> iSheetOpt[8];
    TInt iSheetN;
    TUint iSheetDanger;
    TInt iSheetPressed;
    TAnim iSheetAnim;
    TBool iSheetClosing;
    TInt iSheetChoice;
    // toast
    HBufC* iToast;
    TInt64 iToastUntil;
    TBool iDirty;
    TInt64 iStatStart;
    TInt iStatFrames;
    TInt64 iStatWorst;
    TInt64 iLastFrame;
    };
#endif
