// touch: two-finger touch on Belle. The S60 3rd edition SDK we build with predates
// multi-touch, so the one call that turns it on (RWindowBase::EnableAdvancedPointers,
// export 609 of ws32.dll, frozen since Symbian^3) and the pointer-number getter
// (TAdvancedPointerEvent::DoGetPointerNumber, export 622) are looked up at run time.
// If either is missing the app simply stays single-touch (double tap still zooms).
#ifndef RG_TOUCH_H
#define RG_TOUCH_H
#include <e32base.h>
#include <w32std.h>

class TMultiTouch
    {
public:
    TMultiTouch();
    ~TMultiTouch();
    // before the window is activated; ETrue when two fingers will be reported
    TBool Enable(RWindowBase& aWin);
    TBool On() const { return iOn; }
    // 0 for the first finger, 1 for the second (always 0 when off)
    TInt PointerNumber(const TPointerEvent& aEvent) const;
private:
    RLibrary iLib;
    TBool iLoaded;
    TBool iOn;
    TLibraryFunction iNumber;
    };
#endif
