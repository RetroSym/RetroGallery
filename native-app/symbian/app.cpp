// app: see app.h
#include <eikstart.h>
#include <eikenv.h>
#include <eikbtgpc.h>
#include <avkon.hrh>
#include <aknutils.h>
#include "app.h"
#include "app.hrh"
#include "gallery.h"
#include "galview.h"
#include "ui_log.h"

// CAknAppUiBase::EAknTouchCompatibleFlag of S60 5.0+ (not in the 3.2 SDK):
// without it Symbian^3/Belle may run the app in touch compatibility mode.
const TInt KAknTouchCompatibleFlag = 0x00800000;

CApaDocument* CRgApplication::CreateDocumentL() { return new (ELeave) CRgDocument(*this); }
TUid CRgApplication::AppDllUid() const { return KUidRetroGallery; }
CEikAppUi* CRgDocument::CreateAppUiL() { return new (ELeave) CRgAppUi; }

void CRgAppUi::ConstructL()
    {
    BaseConstructL(EAknEnableSkin | EAppOrientationPortrait | KAknTouchCompatibleFlag);
    UiLogOpen();
    TBuf<16> ver;
    ver.Copy(_L8(RG_VERSION));
    UiLog(_L("RetroGallery %S start"), &ver);
    TRAPD(err, ConstructPartsL());
    if (err != KErrNone)
        {
        UiLog(_L("boot: FAILED %d"), err);
        User::Leave(err);
        }
    }

void CRgAppUi::ConstructPartsL()
    {
    if (StatusPane()) StatusPane()->MakeVisible(EFalse);
    if (Cba()) Cba()->MakeVisible(EFalse);
    RFs& fs = iEikonEnv->FsSession();
    UiLog(_L("boot: gallery"));
    iGal = CGallery::NewL(fs);
    UiLog(_L("boot: view"));
    iView = CGalView::NewL(*iGal);
    AddToStackL(iView);
    UiLog(_L("boot: index and scan"));
    iGal->StartL();
    iFg = ETrue;
    iHb = CPeriodic::NewL(CActive::EPriorityStandard);
    iHb->Start(1000000, 1000000, TCallBack(HeartbeatCb, this));
    UiWatchdogStart();
    HB_STAGE("started");
    }

TInt CRgAppUi::HeartbeatCb(TAny* aSelf)
    {
    CRgAppUi* a = static_cast<CRgAppUi*>(aSelf);
    gHbBeat++;
    a->iHbN++;
    return 0;
    }

CRgAppUi::~CRgAppUi()
    {
    delete iHb;
    UiWatchdogStop();
    if (iView) RemoveFromStack(iView);
    delete iView;            // first: it lets go of the gallery
    delete iGal;
    UiLog(_L("exit"));
    UiLogClose();
    }

void CRgAppUi::HandleCommandL(TInt aCommand)
    {
    switch (aCommand)
        {
    case EEikCmdExit:
    case EAknSoftkeyExit:
    case EAknCmdExit:
        Exit();
        break;
    default:
        break;
        }
    }

void CRgAppUi::HandleForegroundEventL(TBool aForeground)
    {
    CAknAppUi::HandleForegroundEventL(aForeground);
    UiLog(_L("foreground %d"), aForeground);
    iFg = aForeground;
    if (!aForeground) { iWasBg = ETrue; return; }
    // back from the camera or a file manager: pick up new and removed files
    if (iWasBg && iGal) iGal->Rescan();
    if (iView) iView->DrawNow();
    }

LOCAL_C CApaApplication* NewApplication() { return new CRgApplication; }
GLDEF_C TInt E32Main() { return EikStart::RunApplication(NewApplication); }
