// touch: see touch.h
#include "touch.h"
#include "ui_log.h"

const TInt KOrdEnableAdvancedPointers = 609;
const TInt KOrdDoGetPointerNumber = 622;
const TUint KModifierAdvancedPointerEvent = 0x10000000;   // e32keys.h on Symbian^3 and later

typedef void (*TEnableFn)(RWindowBase*);
typedef TInt (*TNumberFn)(const TPointerEvent*);

TMultiTouch::TMultiTouch() : iLoaded(EFalse), iOn(EFalse), iNumber(NULL) {}

TMultiTouch::~TMultiTouch()
    {
    if (iLoaded) iLib.Close();
    }

TBool TMultiTouch::Enable(RWindowBase& aWin)
    {
    // the OS version check: Symbian^3 and Belle say so in the platform version
    if (iLib.Load(_L("ws32.dll")) != KErrNone) { UiLog(_L("touch: ws32 not loadable")); return EFalse; }
    iLoaded = ETrue;
    TLibraryFunction en = iLib.Lookup(KOrdEnableAdvancedPointers);
    iNumber = iLib.Lookup(KOrdDoGetPointerNumber);
    if (!en || !iNumber)
        {
        UiLog(_L("touch: no multi-touch exports, single touch"));
        iNumber = NULL;
        return EFalse;
        }
    ((TEnableFn)en)(&aWin);
    iOn = ETrue;
    UiLog(_L("touch: multi-touch on"));
    return ETrue;
    }

TInt TMultiTouch::PointerNumber(const TPointerEvent& aEvent) const
    {
    if (!iOn || !(aEvent.iModifiers & KModifierAdvancedPointerEvent)) return 0;
    TInt n = ((TNumberFn)iNumber)(&aEvent);
    return n < 0 ? 0 : n;
    }
