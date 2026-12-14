// app: Avkon application shell for RetroGallery (UID 0xE7A3D50A).
// Full screen (no status pane, no softkeys), portrait, touch compatible.
#ifndef RG_APP_H
#define RG_APP_H
#include <aknapp.h>
#include <akndoc.h>
#include <aknappui.h>

const TUid KUidRetroGallery = { 0xE7A3D50A };
class CGallery;
class CGalView;

class CRgApplication : public CAknApplication
    {
private:
    CApaDocument* CreateDocumentL();
    TUid AppDllUid() const;
    };

class CRgDocument : public CAknDocument
    {
public:
    CRgDocument(CEikApplication& aApp) : CAknDocument(aApp) {}
private:
    CEikAppUi* CreateAppUiL();
    };

class CRgAppUi : public CAknAppUi
    {
public:
    void ConstructL();
    ~CRgAppUi();
private:
    void ConstructPartsL();
    void HandleCommandL(TInt aCommand);
    void HandleForegroundEventL(TBool aForeground);
    static TInt HeartbeatCb(TAny* aSelf);
    CPeriodic* iHb;                 // 1 s heartbeat for the watchdog
    TInt iHbN;
    TBool iFg, iWasBg;
    CGallery* iGal;
    CGalView* iView;
    };
#endif
