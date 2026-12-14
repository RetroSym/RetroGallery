// scr_editor: edit a photo. Tools along the bottom: Looks, Adjust, Crop, Curves, Mix.
// The preview is a screen-sized copy; turning, straightening and cropping it is redone
// only when those change, so the dials redo just the colours (a few ms per frame).
// Edits are kept as a recipe beside the photo (reopen, revert, copy / paste), and Save
// writes a new full-size copy "name_edited.jpg" next to the original, which stays as it was.
#include "screens.h"
#include "bmputil.h"
#include "editsave.h"
#include "ui_log.h"
#include "../core/render.h"
#include "../core/history.h"
#include "../core/gesture.h"
#include "../core/exif.h"

using namespace gl;

enum { EToolLooks, EToolAdjust, EToolCrop, EToolCurves, EToolMix, EToolCount };
enum { EZoneNone, EZoneTop, EZonePreview, EZoneTool, EZoneTabs };
enum { ESheetCancel = 1 };

_LIT(KS_16x9, "16:9");
_LIT(KS_3x4, "3:4");
_LIT(KS_4x3, "4:3");
_LIT(KS_9x16, "9:16");
_LIT(KS_Adjust, "Adjust");
_LIT(KS_Aqua, "Aqua");
_LIT(KS_Blue, "Blue");
_LIT(KS_Brightness, "Brightness");
_LIT(KS_Color, "Color");
_LIT(KS_Contrast, "Contrast");
_LIT(KS_Crop, "Crop");
_LIT(KS_Curves, "Curves");
_LIT(KS_Exposure, "Exposure");
_LIT(KS_Free, "Free");
_LIT(KS_Green, "Green");
_LIT(KS_Highlights, "Highlights");
_LIT(KS_Hue, "Hue");
_LIT(KS_Looks, "Looks");
_LIT(KS_Luminance, "Luminance");
_LIT(KS_Magenta, "Magenta");
_LIT(KS_Orange, "Orange");
_LIT(KS_Original, "Original");
_LIT(KS_Purple, "Purple");
_LIT(KS_RGB, "RGB");
_LIT(KS_Red, "Red");
_LIT(KS_Saturation, "Saturation");
_LIT(KS_Shadows, "Shadows");
_LIT(KS_Sharpen, "Sharpen");
_LIT(KS_Square, "Square");
_LIT(KS_Tint, "Tint");
_LIT(KS_Vibrance, "Vibrance");
_LIT(KS_Vignette, "Vignette");
_LIT(KS_Warmth, "Warmth");
_LIT(KS_Yellow, "Yellow");

// ---- adjust dials
struct TDial { const TDesC* name; TInt lo, hi, px; TBool stops; };
static const TDial KDials[] =
    {
    { &KS_Exposure, -200, 200, 1, ETrue },
    { &KS_Brightness, -100, 100, 2, EFalse },
    { &KS_Contrast, -100, 100, 2, EFalse },
    { &KS_Highlights, -100, 100, 2, EFalse },
    { &KS_Shadows, -100, 100, 2, EFalse },
    { &KS_Saturation, -100, 100, 2, EFalse },
    { &KS_Vibrance, -100, 100, 2, EFalse },
    { &KS_Warmth, -100, 100, 2, EFalse },
    { &KS_Tint, -100, 100, 2, EFalse },
    { &KS_Vignette, -100, 100, 2, EFalse },
    { &KS_Sharpen, 0, 100, 2, EFalse },
    };
const TInt KDialCount = sizeof(KDials) / sizeof(KDials[0]);

static TInt* DialPtr(EditRecipe& r, TInt i)
    {
    Adjust& a = r.adj;
    switch (i)
        {
        case 0: return &a.exposure;
        case 1: return &a.brightness;
        case 2: return &a.contrast;
        case 3: return &a.highlights;
        case 4: return &a.shadows;
        case 5: return &a.saturation;
        case 6: return &a.vibrance;
        case 7: return &a.warmth;
        case 8: return &a.tint;
        case 9: return &a.vignette;
        default: return &a.sharpen;
        }
    }

static TPtrC Name(const TDesC* aT) { return TPtrC(*aT); }

static const TDesC* const KToolNames[EToolCount] =
    { &KS_Looks, &KS_Adjust, &KS_Crop, &KS_Curves, &KS_Color };
static const TInt KToolIcons[EToolCount] = { EIcLooks, EIcSun, EIcCrop, EIcCurves, EIcPaste };
static const TDesC* const KAspectNames[kAspectCount] =
    { &KS_Free, &KS_Original, &KS_Square, &KS_4x3,
      &KS_3x4, &KS_16x9, &KS_9x16 };
static const TDesC* const KChannelNames[4] =
    { &KS_RGB, &KS_Red, &KS_Green, &KS_Blue };
static const TUint32 KChannelCols[4] = { KUiFg, 0xFF453A, 0x32D74B, 0x0A84FF };
static const TUint32 KBandCols[kMixBands] =
    { 0xFF3B30, 0xFF9500, 0xFFCC00, 0x34C759, 0x5AC8FA, 0x007AFF, 0xAF52DE, 0xFF2D92 };
static const TDesC* const KBandNames[kMixBands] =
    { &KS_Red, &KS_Orange, &KS_Yellow, &KS_Green,
      &KS_Aqua, &KS_Blue, &KS_Purple, &KS_Magenta };
static const TDesC* const KHslNames[3] = { &KS_Hue, &KS_Saturation, &KS_Luminance };

class CEditorScreen : public CGalScreen, public MEditSaveObserver
    {
public:
    CEditorScreen(CGalView& aView) : CGalScreen(aView), iParam(0), iCurvePt(-1) {}
    ~CEditorScreen();
    void ConstructL(TInt aItem);
    void Draw(TUiPainter& aP);
    TBool Animate(TInt64 aNow);
    void Touch(TInt aFinger, TInt aType, const TPoint& aPt, TInt64 aT);
    void SheetChosen(TInt aSheet, TInt aOption);
    TBool Busy() const { return iDown || iStrip.Moving(); }
    TBool Back();
    void Deactivated();
    // MEditSaveObserver
    void SaveProgress(TInt aPermille) { iSaveProgress = aPermille; iView.Redraw(); }
    void SaveDone(TInt aErr, const TDesC& aPath);
private:
    // layout
    TInt TopH() const { return iView.U(52); }
    TInt TabsH() const { return iView.U(56); }
    TInt ToolH() const { return iView.U(124); }
    TInt ToolY() const { return iView.H() - TabsH() - ToolH(); }
    TRect PreviewArea() const { return TRect(0, TopH(), iView.W(), ToolY()); }
    // rendering
    void EnsureRender();
    void MakeLookTilesL();
    void Changed(TBool aGeometry);
    void Commit();
    // drawing parts
    void DrawTop(TUiPainter& aP);
    void DrawTabs(TUiPainter& aP);
    void DrawTool(TUiPainter& aP);
    void DrawRuler(TUiPainter& aP, TInt aY, TInt aValue, TInt aLo, TInt aHi, TInt aPx, TInt aTick);
    void DrawChips(TUiPainter& aP, TInt aY, const TDesC* const* aNames, TInt aN, TInt aSel, TInt aDotMask);
    void DrawCropOverlay(TUiPainter& aP);
    void DrawCurve(TUiPainter& aP);
    void DrawSaving(TUiPainter& aP);
    // touch parts
    TInt ChipAt(TInt aX, const TDesC* const* aNames, TInt aN) const;
    TInt ChipWidth(const TDesC& aName) const;
    void CropDown(const TPoint& aPt);
    void CropMove(const TPoint& aPt);
    void CurveDown(const TPoint& aPt);
    void CurveMove(const TPoint& aPt);
    TRect CurveBox() const;
    Curve& CurCurve();
    TRect CropRectPx() const;
    void SetCropFromPx(const TRect& aR);
    void SetAspect(TInt aAspect);
    void Rotate();
    void Flip();
    TInt* RulerTarget(TInt& aLo, TInt& aHi, TInt& aPx);
    void Save();
    void SetTool(TInt aTool);

    TInt iItem;
    TFileName iPath;
    TInt iOrient;
    EditRecipe iR;
    History iHist;
    // preview pictures
    Vec<u32> iBase;
    TInt iBaseW, iBaseH;
    u32 iHistogram[256];
    Vec<u32> iGeom;
    TInt iGeomW, iGeomH;
    TBool iGeomCrop;
    TBool iGeomDirty, iColourDirty;
    CFbsBitmap* iShow;
    TRect iPicRect;
    CFbsBitmap* iLookTile[kLookCount];
    TBool iTilesTried;
    // tools
    TInt iTool;
    TInt iParam;
    TInt iCurveCh;
    TInt iMixBand, iMixWhat;
    TScroller iStrip;           // sideways chips / looks
    // touch
    TBool iDown, iMoved, iEdited;
    TPoint iDownPt;
    TInt64 iDownT;
    TInt iZone;
    TInt iPressed;
    TInt iDialStart;
    TBool iDialing;
    TBool iStripDrag;
    TInt iCropDrag;             // 0 none, 1 move, 2..5 corners tl tr br bl, 6..9 edges t r b l
    TRect iCropStartPx;
    TInt iCurvePt;
    TBool iCompare;
    // saving
    CEditSaver* iSaver;
    TBool iSaving;
    TInt iSaveProgress;
    };

CGalScreen* NewEditorL(CGalView& aView, TInt aItem)
    {
    CEditorScreen* s = new (ELeave) CEditorScreen(aView);
    CleanupStack::PushL(s);
    s->ConstructL(aItem);
    CleanupStack::Pop(s);
    return s;
    }

CEditorScreen::~CEditorScreen()
    {
    delete iSaver;
    delete iShow;
    for (TInt i = 0; i < kLookCount; i++) delete iLookTile[i];
    }

void CEditorScreen::ConstructL(TInt aItem)
    {
    CGalView& v = iView;
    iItem = aItem;
    v.Gal().PathOf(aItem, iPath);
    TSize full;
    TInt level = 0;
    CFbsBitmap* pic = v.Photos().Picture(aItem, full, &level);
    if (!pic || level < 2) User::Leave(KErrNotReady);     // still opening
    // the working copy: about 1.5x the preview, so crops stay sharp enough
    TRect area = PreviewArea();
    TInt bw = area.Width() * 3 / 2, bh = area.Height() * 3 / 2;
    TSize ps = pic->SizeInPixels();
    TInt w = bw, h = (TInt)((TInt64)ps.iHeight * bw / ps.iWidth);
    if (h > bh) { h = bh; w = (TInt)((TInt64)ps.iWidth * bh / ps.iHeight); }
    if (w > ps.iWidth || h > ps.iHeight) { w = ps.iWidth; h = ps.iHeight; }
    w = Max(w, 8); h = Max(h, 8);
    CFbsBitmap* b = ScaledCopyL(*pic, TRect(ps), TSize(w, h));
    CleanupStack::PushL(b);
    if (!iBase.resize(w * h)) User::Leave(KErrNoMemory);
        {
        TBmpLock lock(*b);
        Image im = BmpImage(*b);
        if (!im.px) User::Leave(KErrNotSupported);
        for (TInt y = 0; y < h; y++) Mem::Copy(iBase.data() + y * w, im.px + y * im.stride, w * 4);
        }
    CleanupStack::PopAndDestroy(b);
    iBaseW = w;
    iBaseH = h;
    Image base = { iBase.data(), w, h, w };
    histogram(base, (u32*)iHistogram, 2);
    // the original's EXIF turn, for the full-size save
    iOrient = 1;
    RFile f;
    if (f.Open(v.Gal().Fs(), iPath, EFileRead | EFileShareReadersOnly) == KErrNone)
        {
        HBufC8* head = HBufC8::New(64 * 1024);
        if (head)
            {
            TPtr8 hp = head->Des();
            f.Read(hp, 64 * 1024);
            JpegInfo ji;
            u32 need = 0;
            if (parseJpeg(hp.Ptr(), hp.Length(), ji, &need) == kJpegOk && ji.orientation >= 1 && ji.orientation <= 8)
                iOrient = ji.orientation;
            delete head;
            }
        f.Close();
        }
    clearRecipe(iR);
    v.Gal().LoadRecipe(aItem, iR);
    iHist.reset(iR);
    iTool = EToolAdjust;
    iGeomDirty = ETrue;
    iSaver = CEditSaver::NewL(v.Gal().Fs(), *this);
    }

void CEditorScreen::Deactivated()
    {
    if (iSaving) { iSaver->Stop(); iSaving = EFalse; }
    }

TBool CEditorScreen::Back()
    {
    if (iSaving) return ETrue;          // finish first
    if (iHist.changed())
        {
        TBuf<32> o0(_L("Revert to Original")), o1(_L("Discard Changes"));
        const TDesC* opts[2] = { &o0, &o1 };
        iView.Sheet(this, ESheetCancel, KNullDesC, opts, 2, 3);
        return ETrue;
        }
    return EFalse;
    }

// ------------------------------------------------------------------ rendering
void CEditorScreen::Changed(TBool aGeometry)
    {
    if (aGeometry) iGeomDirty = ETrue;
    iColourDirty = ETrue;
    iEdited = ETrue;
    iView.Redraw();
    }

void CEditorScreen::Commit()
    {
    if (iEdited) iHist.push(iR);
    iEdited = EFalse;
    }

void CEditorScreen::EnsureRender()
    {
    TBool crop = iTool == EToolCrop;
    TRect area = PreviewArea();
    if (iGeomDirty || crop != iGeomCrop || !iShow)
        {
        EditRecipe g = iR;
        if (crop) { g.cropX = g.cropY = 0; g.cropW = g.cropH = 10000; }
        TInt ow, oh;
        recipeOutSize(g, iBaseW, iBaseH, ow, oh);
        TInt margin = crop ? iView.U(28) : iView.U(8);
        TInt aw = area.Width() - 2 * margin, ah = area.Height() - 2 * margin;
        TInt gw = aw, gh = (TInt)((TInt64)oh * aw / ow);
        if (gh > ah) { gh = ah; gw = (TInt)((TInt64)ow * ah / oh); }
        gw = Max(gw, 4); gh = Max(gh, 4);
        if (!iGeom.resize(gw * gh)) return;
        Image src = { iBase.data(), iBaseW, iBaseH, iBaseW };
        Image out = { iGeom.data(), gw, gh, gw };
        Renderer r;
        if (r.start(src, g, out, (const u32*)iHistogram, ETrue, EFalse)) r.run();
        iGeomW = gw;
        iGeomH = gh;
        iGeomCrop = crop;
        iGeomDirty = EFalse;
        iColourDirty = ETrue;
        if (!iShow || iShow->SizeInPixels() != TSize(gw, gh))
            {
            delete iShow;
            iShow = NULL;
            TRAPD(err, iShow = NewBitmapL(TSize(gw, gh)));
            if (err != KErrNone) return;
            }
        iPicRect = TRect(TPoint(area.iTl.iX + (area.Width() - gw) / 2, area.iTl.iY + (area.Height() - gh) / 2), TSize(gw, gh));
        }
    if (iColourDirty && iShow)
        {
        TBmpLock lock(*iShow);
        Image out = BmpImage(*iShow);
        Image src = { iGeom.data(), iGeomW, iGeomH, iGeomW };
        if (iCompare)
            {
            for (TInt y = 0; y < iGeomH; y++) Mem::Copy(out.px + y * out.stride, src.px + y * iGeomW, iGeomW * 4);
            }
        else
            {
            Renderer r;
            if (r.start(src, iR, out, (const u32*)iHistogram, EFalse, ETrue)) r.run();
            }
        iColourDirty = EFalse;
        }
    }

void CEditorScreen::MakeLookTilesL()
    {
    iTilesTried = ETrue;
    TInt t = iView.U(64);
    Vec<u32> sq;
    if (!sq.resize(t * t)) return;
    TInt side = Min(iBaseW, iBaseH);
    Image src = { iBase.data(), iBaseW, iBaseH, iBaseW };
    Image small = { sq.data(), t, t, t };
    scaleBilinear(src, (iBaseW - side) / 2, (iBaseH - side) / 2, side, side, small);
    for (TInt l = 0; l < kLookCount; l++)
        {
        CFbsBitmap* b = NewBitmapL(TSize(t, t));
        iLookTile[l] = b;
        EditRecipe r;
        clearRecipe(r);
        r.look = l;
        TBmpLock lock(*b);
        Image out = BmpImage(*b);
        Renderer rd;
        if (rd.start(small, r, out, (const u32*)iHistogram, EFalse, ETrue)) rd.run();
        }
    }

// ------------------------------------------------------------------ drawing
void CEditorScreen::Draw(TUiPainter& aP)
    {
    CGalView& v = iView;
    EnsureRender();
    aP.Rect(0, 0, v.W(), v.H(), KUiBg);
    if (iShow)
        {
        aP.Gc().BitBlt(iPicRect.iTl, iShow);
        }
    if (iTool == EToolCrop) DrawCropOverlay(aP);
    if (iTool == EToolCurves) DrawCurve(aP);
    if (iCompare) aP.TextCentre(v.W() / 2, TopH() + v.U(8), _L("Original"), KUiFg, v.U(13), ETrue);
    DrawTop(aP);
    DrawTool(aP);
    DrawTabs(aP);
    if (iSaving) DrawSaving(aP);
    }

void CEditorScreen::DrawTop(TUiPainter& aP)
    {
    CGalView& v = iView;
    TInt h = TopH();
    aP.Rect(0, 0, v.W(), h, KUiBar);
    aP.Text(v.U(14), (h - v.U(16)) / 2, _L("Cancel"), iPressed == 100 ? KUiDim : KUiFg, v.U(16));
    TInt sw = aP.Width(_L("Save"), v.U(16), ETrue);
    aP.Text(v.W() - v.U(14) - sw, (h - v.U(16)) / 2, _L("Save"),
            iHist.changed() ? (iPressed == 101 ? KUiDim : KUiAcc) : KUiDim, v.U(16), ETrue);
    aP.Icon(EIcUndo, v.W() / 2 - v.U(26), h / 2, v.U(20), iHist.canUndo() ? KUiFg : KUiDim);
    aP.Icon(EIcRedo, v.W() / 2 + v.U(26), h / 2, v.U(20), iHist.canRedo() ? KUiFg : KUiDim);
    }

void CEditorScreen::DrawTabs(TUiPainter& aP)
    {
    CGalView& v = iView;
    TInt y = v.H() - TabsH();
    aP.Rect(0, y, v.W(), v.H(), KUiBar);
    TInt tw = v.W() / EToolCount;
    for (TInt i = 0; i < EToolCount; i++)
        {
        TUint32 c = i == iTool ? KUiAcc : KUiSub;
        TInt cx = tw * i + tw / 2;
        aP.Icon(KToolIcons[i], cx, y + v.U(20), v.U(20), c);
        aP.TextCentre(cx, y + v.U(34), Name(KToolNames[i]), c, v.U(11));
        }
    }

TInt CEditorScreen::ChipWidth(const TDesC& aName) const
    {
    // close enough without a painter: average glyph width at 14 px
    return iView.U(24) + aName.Length() * iView.U(8);
    }

void CEditorScreen::DrawChips(TUiPainter& aP, TInt aY, const TDesC* const* aNames, TInt aN, TInt aSel, TInt aDotMask)
    {
    CGalView& v = iView;
    TInt x = v.U(12) - iStrip.Pos();
    TInt h = v.U(32);
    for (TInt i = 0; i < aN; i++)
        {
        TPtrC n = Name(aNames[i]);
        TInt w = ChipWidth(n);
        if (x + w > 0 && x < v.W())
            {
            aP.RRect(x, aY, x + w, aY + h, h / 2, i == aSel ? KUiFg : KUiChip);
            aP.TextCentre(x + w / 2, aY + (h - v.U(13)) / 2 - 1, n, i == aSel ? 0x000000 : KUiFg, v.U(13), i == aSel);
            if (aDotMask & (1 << i)) aP.Circle(x + w - v.U(8), aY + v.U(7), v.U(3), KUiAcc);
            }
        x += w + v.U(8);
        }
    }

TInt CEditorScreen::ChipAt(TInt aX, const TDesC* const* aNames, TInt aN) const
    {
    CGalView& v = iView;
    TInt x = v.U(12) - iStrip.Pos();
    for (TInt i = 0; i < aN; i++)
        {
        TInt w = ChipWidth(Name(aNames[i]));
        if (aX >= x - v.U(4) && aX < x + w + v.U(4)) return i;
        x += w + v.U(8);
        }
    return -1;
    }

void CEditorScreen::DrawRuler(TUiPainter& aP, TInt aY, TInt aValue, TInt aLo, TInt aHi, TInt aPx, TInt aTick)
    {
    CGalView& v = iView;
    TInt cx = v.W() / 2;
    TInt px = v.U(aPx);
    if (px < 1) px = 1;
    // ticks: every aTick steps, long ones every 5 ticks and at zero
    TInt first = aLo - (aLo % aTick);
    for (TInt k = first; k <= aHi; k += aTick)
        {
        if (k < aLo) continue;
        TInt x = cx + (k - aValue) * px;
        if (x < 0 || x >= v.W()) continue;
        TBool big = k == 0 || (k / aTick) % 5 == 0;
        TInt th = big ? v.U(16) : v.U(9);
        aP.Rect(x, aY + v.U(20) - th / 2, x + 1, aY + v.U(20) + th / 2, k == 0 ? KUiFg : KUiDim);
        }
    // fade at both ends
    for (TInt i = 0; i < 6; i++)
        {
        v.Dim(aP.Gc(), TRect(i * v.U(6), aY, (i + 1) * v.U(6), aY + v.U(40)), 255 - i * 42);
        v.Dim(aP.Gc(), TRect(v.W() - (i + 1) * v.U(6), aY, v.W() - i * v.U(6), aY + v.U(40)), 255 - i * 42);
        }
    aP.RRect(cx - 1, aY + v.U(4), cx + 2, aY + v.U(36), 1, KUiAcc);
    }

TInt* CEditorScreen::RulerTarget(TInt& aLo, TInt& aHi, TInt& aPx)
    {
    if (iTool == EToolAdjust)
        {
        aLo = KDials[iParam].lo; aHi = KDials[iParam].hi; aPx = KDials[iParam].px;
        return DialPtr(iR, iParam);
        }
    if (iTool == EToolCrop) { aLo = -450; aHi = 450; aPx = 1; return &iR.straightenTenths; }
    if (iTool == EToolMix)
        {
        aLo = -100; aHi = 100; aPx = 2;
        if (iMixWhat == 0) return &iR.mix.hue[iMixBand];
        if (iMixWhat == 1) return &iR.mix.sat[iMixBand];
        return &iR.mix.lum[iMixBand];
        }
    return NULL;
    }

void CEditorScreen::DrawTool(TUiPainter& aP)
    {
    CGalView& v = iView;
    TInt y0 = ToolY();
    aP.Rect(0, y0, v.W(), y0 + ToolH(), KUiBg);
    TBuf<40> t;
    switch (iTool)
        {
    case EToolLooks:
        {
        if (!iTilesTried) TRAP_IGNORE(MakeLookTilesL());
        TInt ts = v.U(64), gap = v.U(10);
        TInt x = v.U(12) - iStrip.Pos();
        for (TInt l = 0; l < kLookCount; l++, x += ts + gap)
            {
            if (x + ts < 0 || x > v.W()) continue;
            TInt y = y0 + v.U(14);
            if (iLookTile[l]) aP.Gc().BitBlt(TPoint(x, y), iLookTile[l]);
            else aP.Rect(x, y, x + ts, y + ts, KUiCell);
            if (l == iR.look) { aP.Frame(x - 2, y - 2, x + ts + 2, y + ts + 2, KUiAcc); aP.Frame(x - 1, y - 1, x + ts + 1, y + ts + 1, KUiAcc); }
            t.Copy(TPtrC8((const TUint8*)lookName(l)));
            aP.TextCentre(x + ts / 2, y + ts + v.U(8), t, l == iR.look ? KUiFg : KUiSub, v.U(12), l == iR.look);
            }
        }
        break;
    case EToolAdjust:
        {
        TInt mask = 0;
        for (TInt i = 0; i < KDialCount; i++) if (*DialPtr(iR, i)) mask |= 1 << i;
        const TDesC* names[KDialCount];
        for (TInt i = 0; i < KDialCount; i++) names[i] = KDials[i].name;
        DrawChips(aP, y0 + v.U(10), names, KDialCount, iParam, mask);
        char buf[16];
        dialText(*DialPtr(iR, iParam), KDials[iParam].stops != EFalse, buf);
        t.Copy(TPtrC8((const TUint8*)buf));
        aP.TextCentre(v.W() / 2, y0 + v.U(52), t, *DialPtr(iR, iParam) ? KUiAcc : KUiFg, v.U(15), ETrue);
        DrawRuler(aP, y0 + v.U(76), *DialPtr(iR, iParam), KDials[iParam].lo, KDials[iParam].hi, KDials[iParam].px, KDials[iParam].stops ? 10 : 5);
        }
        break;
    case EToolCrop:
        {
        DrawChips(aP, y0 + v.U(10), KAspectNames, kAspectCount, iR.aspect, 0);
        TInt a = iR.straightenTenths;
        t.Zero();
        if (a < 0) t.Append('-');
        t.AppendNum(Abs(a) / 10);
        t.Append('.');
        t.AppendNum(Abs(a) % 10);
        t.Append(TChar(0xB0));
        aP.TextCentre(v.W() / 2, y0 + v.U(52), t, a ? KUiAcc : KUiFg, v.U(15), ETrue);
        aP.Icon(EIcRotate, v.U(30), y0 + v.U(60), v.U(22), iPressed == 200 ? KUiDim : KUiFg);
        aP.Icon(EIcFlip, v.W() - v.U(30), y0 + v.U(60), v.U(22), iPressed == 201 ? KUiDim : KUiFg);
        DrawRuler(aP, y0 + v.U(80), a, -450, 450, 1, 10);
        }
        break;
    case EToolCurves:
        {
        TInt mask = 0;
        if (iR.adj.curveRgb.n) mask |= 1;
        if (iR.adj.curveR.n) mask |= 2;
        if (iR.adj.curveG.n) mask |= 4;
        if (iR.adj.curveB.n) mask |= 8;
        DrawChips(aP, y0 + v.U(10), KChannelNames, 4, iCurveCh, mask);
        aP.Wrap(_L("Tap the line to add a point and drag it. Drag a point out of the box to remove it."),
                v.U(20), y0 + v.U(56), v.W() - v.U(40), v.U(13), KUiSub, 3, EFalse, v.U(18), ETrue);
        TInt rw = aP.Width(_L("Reset"), v.U(14));
        aP.Text(v.W() - v.U(20) - rw, y0 + v.U(100), _L("Reset"), CurCurve().n ? KUiAcc : KUiDim, v.U(14));
        }
        break;
    case EToolMix:
        {
        TInt n = kMixBands;
        TInt step = v.W() / n;
        for (TInt b = 0; b < n; b++)
            {
            TInt cx = step * b + step / 2, cy = y0 + v.U(22);
            if (b == iMixBand) aP.Ring(cx, cy, v.U(15), KUiFg, 2);
            aP.Circle(cx, cy, v.U(11), KBandCols[b]);
            if (iR.mix.hue[b] || iR.mix.sat[b] || iR.mix.lum[b]) aP.Circle(cx, cy + v.U(19), v.U(2), KUiAcc);
            }
        // Hue / Saturation / Luminance
        TInt sy = y0 + v.U(46);
        TInt sw = (v.W() - v.U(40)) / 3;
        aP.RRect(v.U(20), sy, v.W() - v.U(20), sy + v.U(28), v.U(8), KUiChip);
        aP.RRect(v.U(20) + sw * iMixWhat + 2, sy + 2, v.U(20) + sw * (iMixWhat + 1) - 2, sy + v.U(28) - 2, v.U(7), KUiCard2);
        for (TInt k = 0; k < 3; k++)
            aP.TextCentre(v.U(20) + sw * k + sw / 2, sy + v.U(7), Name(KHslNames[k]), k == iMixWhat ? KUiFg : KUiSub, v.U(12), k == iMixWhat);
        TInt lo, hi, px;
        TInt* val = RulerTarget(lo, hi, px);
        t.Copy(Name(KBandNames[iMixBand]));
        t.Append(_L("  "));
        char buf[16];
        dialText(*val, false, buf);
        TBuf<8> vb;
        vb.Copy(TPtrC8((const TUint8*)buf));
        t.Append(vb);
        aP.TextCentre(v.W() / 2, y0 + v.U(78), t, *val ? KUiAcc : KUiSub, v.U(12));
        DrawRuler(aP, y0 + v.U(88), *val, lo, hi, px, 5);
        }
        break;
        }
    }

TRect CEditorScreen::CropRectPx() const
    {
    // crop rect on screen, inside iPicRect (which shows the whole turned picture)
    TInt w = iPicRect.Width(), h = iPicRect.Height();
    TInt x1 = iPicRect.iTl.iX + (TInt)((TInt64)iR.cropX * w / 10000);
    TInt y1 = iPicRect.iTl.iY + (TInt)((TInt64)iR.cropY * h / 10000);
    TInt x2 = iPicRect.iTl.iX + (TInt)((TInt64)(iR.cropX + iR.cropW) * w / 10000);
    TInt y2 = iPicRect.iTl.iY + (TInt)((TInt64)(iR.cropY + iR.cropH) * h / 10000);
    return TRect(x1, y1, x2, y2);
    }

void CEditorScreen::SetCropFromPx(const TRect& aR)
    {
    TInt w = Max(1, iPicRect.Width()), h = Max(1, iPicRect.Height());
    iR.cropX = (TInt)((TInt64)(aR.iTl.iX - iPicRect.iTl.iX) * 10000 / w);
    iR.cropY = (TInt)((TInt64)(aR.iTl.iY - iPicRect.iTl.iY) * 10000 / h);
    iR.cropW = (TInt)((TInt64)aR.Width() * 10000 / w);
    iR.cropH = (TInt)((TInt64)aR.Height() * 10000 / h);
    if (iR.cropX < 0) iR.cropX = 0;
    if (iR.cropY < 0) iR.cropY = 0;
    if (iR.cropX + iR.cropW > 10000) iR.cropW = 10000 - iR.cropX;
    if (iR.cropY + iR.cropH > 10000) iR.cropH = 10000 - iR.cropY;
    }

void CEditorScreen::DrawCropOverlay(TUiPainter& aP)
    {
    CGalView& v = iView;
    TRect c = CropRectPx();
    TRect a = PreviewArea();
    // dim what will be cut off
    v.Dim(aP.Gc(), TRect(a.iTl.iX, a.iTl.iY, a.iBr.iX, c.iTl.iY), 150);
    v.Dim(aP.Gc(), TRect(a.iTl.iX, c.iBr.iY, a.iBr.iX, a.iBr.iY), 150);
    v.Dim(aP.Gc(), TRect(a.iTl.iX, c.iTl.iY, c.iTl.iX, c.iBr.iY), 150);
    v.Dim(aP.Gc(), TRect(c.iBr.iX, c.iTl.iY, a.iBr.iX, c.iBr.iY), 150);
    aP.Frame(c.iTl.iX, c.iTl.iY, c.iBr.iX, c.iBr.iY, KUiFg);
    if (iCropDrag)
        {
        // thirds while dragging
        for (TInt k = 1; k < 3; k++)
            {
            TInt x = c.iTl.iX + c.Width() * k / 3, y = c.iTl.iY + c.Height() * k / 3;
            aP.Rect(x, c.iTl.iY, x + 1, c.iBr.iY, 0x8E8E93);
            aP.Rect(c.iTl.iX, y, c.iBr.iX, y + 1, 0x8E8E93);
            }
        }
    // corner handles
    TInt L = v.U(18), T = v.U(4);
    TPoint cs[4] = { c.iTl, TPoint(c.iBr.iX, c.iTl.iY), c.iBr, TPoint(c.iTl.iX, c.iBr.iY) };
    TInt dx[4] = { 1, -1, -1, 1 }, dy[4] = { 1, 1, -1, -1 };
    for (TInt i = 0; i < 4; i++)
        {
        TInt x = cs[i].iX, y = cs[i].iY;
        TInt xa = dx[i] > 0 ? x - T / 2 : x - L, xb = dx[i] > 0 ? x + L : x + T / 2;
        TInt ya = dy[i] > 0 ? y - T / 2 : y - T / 2;
        aP.Rect(Min(xa, xb), ya, Max(xa, xb), ya + T, KUiFg);
        TInt yb = dy[i] > 0 ? y + L : y - L;
        aP.Rect(x - T / 2, Min(y, yb), x + T / 2, Max(y, yb), KUiFg);
        }
    }

TRect CEditorScreen::CurveBox() const
    {
    TRect a = PreviewArea();
    TInt s = Min(a.Width(), a.Height()) - iView.U(48);
    return TRect(TPoint(a.iTl.iX + (a.Width() - s) / 2, a.iTl.iY + (a.Height() - s) / 2), TSize(s, s));
    }

Curve& CEditorScreen::CurCurve()
    {
    switch (iCurveCh)
        {
        case 1: return iR.adj.curveR;
        case 2: return iR.adj.curveG;
        case 3: return iR.adj.curveB;
        default: return iR.adj.curveRgb;
        }
    }

void CEditorScreen::DrawCurve(TUiPainter& aP)
    {
    CGalView& v = iView;
    TRect b = CurveBox();
    v.Dim(aP.Gc(), b, 140);
    for (TInt k = 1; k < 4; k++)
        {
        TInt x = b.iTl.iX + b.Width() * k / 4, y = b.iTl.iY + b.Height() * k / 4;
        aP.Rect(x, b.iTl.iY, x + 1, b.iBr.iY, 0x48484A);
        aP.Rect(b.iTl.iX, y, b.iBr.iX, y + 1, 0x48484A);
        }
    aP.Frame(b.iTl.iX, b.iTl.iY, b.iBr.iX, b.iBr.iY, 0x636366);
    Curve& c = CurCurve();
    u8 tab[256];
    curveTable(c, tab);
    TPoint pts[65];
    for (TInt i = 0; i <= 64; i++)
        {
        TInt x = Min(255, i * 4);
        pts[i] = TPoint(b.iTl.iX + x * (b.Width() - 1) / 255, b.iBr.iY - 1 - tab[x] * (b.Height() - 1) / 255);
        }
    TUint32 col = KChannelCols[iCurveCh];
    aP.Lines(pts, 65, col, 2);
    for (TInt i = 0; i < c.n; i++)
        {
        TInt x = b.iTl.iX + c.x[i] * (b.Width() - 1) / 255, y = b.iBr.iY - 1 - c.y[i] * (b.Height() - 1) / 255;
        aP.Circle(x, y, v.U(7), i == iCurvePt ? KUiAcc : col);
        aP.Circle(x, y, v.U(4), 0x000000);
        }
    }

void CEditorScreen::DrawSaving(TUiPainter& aP)
    {
    CGalView& v = iView;
    v.Dim(aP.Gc(), TRect(0, 0, v.W(), v.H()), 170);
    TInt w = v.W() - v.U(80), h = v.U(96);
    TInt x = v.U(40), y = (v.H() - h) / 2;
    aP.RRect(x, y, x + w, y + h, v.U(14), KUiCard);
    aP.TextCentre(v.W() / 2, y + v.U(20), _L("Saving a copy"), KUiFg, v.U(16), ETrue);
    TInt bx = x + v.U(20), bw = w - v.U(40), by = y + v.U(60);
    aP.RRect(bx, by, bx + bw, by + v.U(6), v.U(3), KUiCard2);
    aP.RRect(bx, by, bx + Max(v.U(6), bw * iSaveProgress / 1000), by + v.U(6), v.U(3), KUiAcc);
    }

// ------------------------------------------------------------------ actions
void CEditorScreen::SetTool(TInt aTool)
    {
    if (aTool == iTool) return;
    Commit();
    iTool = aTool;
    iStrip.SetMax(0);
    iStrip.SetPos(0);
    iCurvePt = -1;
    iView.Redraw();
    }

void CEditorScreen::SetAspect(TInt aAspect)
    {
    iR.aspect = aAspect;
    if (aAspect == kAspectFree) { Changed(ETrue); Commit(); return; }
    TInt x, y, w, h;
    TInt pw = iPicRect.Width(), ph = iPicRect.Height();
    if (aAspect == kAspectOriginal) { x = 0; y = 0; w = pw; h = ph; }
    else aspectRect(aAspect, pw, ph, x, y, w, h);
    SetCropFromPx(TRect(TPoint(iPicRect.iTl.iX + x, iPicRect.iTl.iY + y), TSize(w, h)));
    Changed(ETrue);
    Commit();
    }

void CEditorScreen::Rotate()
    {
    // a quarter turn clockwise; the crop turns with the picture
    TInt x = iR.cropX, y = iR.cropY, w = iR.cropW, h = iR.cropH;
    iR.cropX = 10000 - y - h; iR.cropY = x; iR.cropW = h; iR.cropH = w;
    iR.quarterTurns = (iR.quarterTurns + 1) & 3;
    static const TInt swapAspect[kAspectCount] = { kAspectFree, kAspectOriginal, kAspect1x1, kAspect3x4, kAspect4x3, kAspect9x16, kAspect16x9 };
    if (iR.aspect >= 0 && iR.aspect < kAspectCount) iR.aspect = swapAspect[iR.aspect];
    Changed(ETrue);
    Commit();
    }

void CEditorScreen::Flip()
    {
    // mirror what is on screen: see render.h for the order of the steps
    iR.flip ^= 1;
    if (iR.quarterTurns & 1) iR.quarterTurns = (iR.quarterTurns + 2) & 3;
    iR.straightenTenths = -iR.straightenTenths;
    iR.cropX = 10000 - iR.cropX - iR.cropW;
    Changed(ETrue);
    Commit();
    }

void CEditorScreen::Save()
    {
    CGalView& v = iView;
    if (!iHist.changed() && !iEdited) { v.Pop(ETransFade); return; }
    Commit();
    TRAPD(err, v.Gal().SaveRecipeL(iPath, iR));
    if (recipeIsIdentity(iR)) { v.Pop(ETransFade); return; }
    TFileName dst;
    v.Gal().EditedName(iPath, dst);
    TRAP(err, iSaver->StartL(iPath, dst, iR, iOrient));
    if (err != KErrNone) { v.Toast(err == KErrNoMemory ? _L("Not enough memory to save") : _L("Can't save this photo")); return; }
    iSaving = ETrue;
    iSaveProgress = 0;
    v.Redraw();
    }

void CEditorScreen::SaveDone(TInt aErr, const TDesC& aPath)
    {
    CGalView& v = iView;
    iSaving = EFalse;
    if (aErr != KErrNone)
        {
        v.Toast(aErr == KErrNoMemory ? _L("Not enough memory to save") :
                aErr == KErrDiskFull ? _L("The memory card is full") : _L("Can't save this photo"));
        v.Redraw();
        return;
        }
    TRAP_IGNORE(v.Gal().AddFileL(aPath));
    v.Gal().Announce(EGalLibrary);
    v.Toast(_L("Saved as a copy beside the original"));
    v.Pop(ETransFade);
    }

void CEditorScreen::SheetChosen(TInt aSheet, TInt aOption)
    {
    if (aSheet != ESheetCancel || aOption < 0) return;
    if (aOption == 0)
        {
        // back to the untouched photo (undo can bring the edits back)
        clearRecipe(iR);
        iEdited = ETrue;
        Changed(ETrue);
        Commit();
        return;
        }
    iView.Pop(ETransFade);
    }

// ------------------------------------------------------------------ crop and curve touch
void CEditorScreen::CropDown(const TPoint& aPt)
    {
    CGalView& v = iView;
    TRect c = CropRectPx();
    TInt g = v.U(26);
    TPoint cs[4] = { c.iTl, TPoint(c.iBr.iX, c.iTl.iY), c.iBr, TPoint(c.iTl.iX, c.iBr.iY) };
    iCropDrag = 0;
    for (TInt i = 0; i < 4; i++)
        if (Abs(aPt.iX - cs[i].iX) < g && Abs(aPt.iY - cs[i].iY) < g) { iCropDrag = 2 + i; break; }
    if (!iCropDrag && iR.aspect == kAspectFree)
        {
        if (Abs(aPt.iY - c.iTl.iY) < g / 2 && aPt.iX > c.iTl.iX && aPt.iX < c.iBr.iX) iCropDrag = 6;
        else if (Abs(aPt.iX - c.iBr.iX) < g / 2 && aPt.iY > c.iTl.iY && aPt.iY < c.iBr.iY) iCropDrag = 7;
        else if (Abs(aPt.iY - c.iBr.iY) < g / 2 && aPt.iX > c.iTl.iX && aPt.iX < c.iBr.iX) iCropDrag = 8;
        else if (Abs(aPt.iX - c.iTl.iX) < g / 2 && aPt.iY > c.iTl.iY && aPt.iY < c.iBr.iY) iCropDrag = 9;
        }
    if (!iCropDrag && c.Contains(aPt)) iCropDrag = 1;
    iCropStartPx = c;
    }

void CEditorScreen::CropMove(const TPoint& aPt)
    {
    CGalView& v = iView;
    if (!iCropDrag) return;
    TInt dx = aPt.iX - iDownPt.iX, dy = aPt.iY - iDownPt.iY;
    TRect s = iCropStartPx, r = s, p = iPicRect;
    TInt minS = v.U(40);
    if (iCropDrag == 1)
        {
        r.Move(dx, dy);
        if (r.iTl.iX < p.iTl.iX) r.Move(p.iTl.iX - r.iTl.iX, 0);
        if (r.iTl.iY < p.iTl.iY) r.Move(0, p.iTl.iY - r.iTl.iY);
        if (r.iBr.iX > p.iBr.iX) r.Move(p.iBr.iX - r.iBr.iX, 0);
        if (r.iBr.iY > p.iBr.iY) r.Move(0, p.iBr.iY - r.iBr.iY);
        }
    else if (iCropDrag >= 6)
        {
        if (iCropDrag == 6) r.iTl.iY = Max(p.iTl.iY, Min(s.iBr.iY - minS, s.iTl.iY + dy));
        if (iCropDrag == 7) r.iBr.iX = Min(p.iBr.iX, Max(s.iTl.iX + minS, s.iBr.iX + dx));
        if (iCropDrag == 8) r.iBr.iY = Min(p.iBr.iY, Max(s.iTl.iY + minS, s.iBr.iY + dy));
        if (iCropDrag == 9) r.iTl.iX = Max(p.iTl.iX, Min(s.iBr.iX - minS, s.iTl.iX + dx));
        }
    else
        {
        // corner: the opposite corner stays
        TInt k = iCropDrag - 2;                 // 0 tl, 1 tr, 2 br, 3 bl
        TBool left = k == 0 || k == 3, top = k == 0 || k == 1;
        TInt ax = left ? s.iBr.iX : s.iTl.iX, ay = top ? s.iBr.iY : s.iTl.iY;      // anchor
        TInt cx = (left ? s.iTl.iX : s.iBr.iX) + dx, cy = (top ? s.iTl.iY : s.iBr.iY) + dy;
        cx = Max(p.iTl.iX, Min(p.iBr.iX, cx));
        cy = Max(p.iTl.iY, Min(p.iBr.iY, cy));
        TInt w = Max(minS, Abs(ax - cx)), h = Max(minS, Abs(ay - cy));
        if (iR.aspect != kAspectFree)
            {
            // keep the shape: follow whichever side moved more
            TInt sw = Max(1, s.Width()), sh = Max(1, s.Height());
            if (w * sh > h * sw) h = (TInt)((TInt64)w * sh / sw); else w = (TInt)((TInt64)h * sw / sh);
            // and stay inside the picture
            TInt maxW = left ? ax - p.iTl.iX : p.iBr.iX - ax;
            TInt maxH = top ? ay - p.iTl.iY : p.iBr.iY - ay;
            if (w > maxW) { w = maxW; h = (TInt)((TInt64)w * sh / sw); }
            if (h > maxH) { h = maxH; w = (TInt)((TInt64)h * sw / sh); }
            }
        r.iTl.iX = left ? ax - w : ax; r.iBr.iX = left ? ax : ax + w;
        r.iTl.iY = top ? ay - h : ay; r.iBr.iY = top ? ay : ay + h;
        }
    SetCropFromPx(r);
    iEdited = ETrue;
    v.Redraw();
    }

static void RemovePoint(Curve& c, TInt i)
    {
    for (TInt k = i; k + 1 < c.n; k++) { c.x[k] = c.x[k + 1]; c.y[k] = c.y[k + 1]; }
    c.n--;
    }

static TInt FindPoint(const Curve& c, TInt x)
    {
    for (TInt i = 0; i < c.n; i++) if (c.x[i] == x) return i;
    return -1;
    }

void CEditorScreen::CurveDown(const TPoint& aPt)
    {
    CGalView& v = iView;
    TRect b = CurveBox();
    iCurvePt = -1;
    if (!TRect(b.iTl - TPoint(v.U(16), v.U(16)), b.iBr + TPoint(v.U(16), v.U(16))).Contains(aPt)) return;
    Curve& c = CurCurve();
    TInt x = Max(0, Min(255, (aPt.iX - b.iTl.iX) * 255 / Max(1, b.Width() - 1)));
    TInt y = Max(0, Min(255, (b.iBr.iY - 1 - aPt.iY) * 255 / Max(1, b.Height() - 1)));
    // an existing point near the finger?
    TInt best = -1, bestD = v.U(22);
    for (TInt i = 0; i < c.n; i++)
        {
        TInt px = b.iTl.iX + c.x[i] * (b.Width() - 1) / 255, py = b.iBr.iY - 1 - c.y[i] * (b.Height() - 1) / 255;
        TInt d = Max(Abs(px - aPt.iX), Abs(py - aPt.iY));
        if (d < bestD) { bestD = d; best = i; }
        }
    if (best >= 0) { iCurvePt = best; return; }
    // the ends of the line can be moved too
    u8 tab[256];
    curveTable(c, tab);
    if (x < 12) x = 0;
    if (x > 243) x = 255;
    if (Abs(tab[x] - y) > 40 && x != 0 && x != 255) return;       // not near the line
    if (addCurvePoint(c, x, x == 0 || x == 255 ? tab[x] : y))
        {
        iCurvePt = FindPoint(c, x);
        Changed(EFalse);
        }
    }

void CEditorScreen::CurveMove(const TPoint& aPt)
    {
    CGalView& v = iView;
    if (iCurvePt < 0) return;
    Curve& c = CurCurve();
    TRect b = CurveBox();
    TInt i = iCurvePt;
    // dragged well outside the box: remove it
    if (aPt.iY < b.iTl.iY - v.U(36) || aPt.iY > b.iBr.iY + v.U(36))
        {
        RemovePoint(c, i);
        iCurvePt = -1;
        Changed(EFalse);
        return;
        }
    TInt x = Max(0, Min(255, (aPt.iX - b.iTl.iX) * 255 / Max(1, b.Width() - 1)));
    TInt y = Max(0, Min(255, (b.iBr.iY - 1 - aPt.iY) * 255 / Max(1, b.Height() - 1)));
    // stay between the neighbours; the end points keep their x
    TInt lo = i > 0 ? c.x[i - 1] + 4 : 0, hi = i + 1 < c.n ? c.x[i + 1] - 4 : 255;
    if (c.x[i] == 0 || c.x[i] == 255) x = c.x[i];
    else x = Max(lo, Min(hi, x));
    if (x < 0 || x > 255 || lo > hi) return;
    c.x[i] = (u8)x;
    c.y[i] = (u8)y;
    Changed(EFalse);
    }

// ------------------------------------------------------------------ touch
TBool CEditorScreen::Animate(TInt64 aNow)
    {
    TBool more = iStrip.Step(aNow);
    // press and hold on the picture: show the original
    if (iDown && iZone == EZonePreview && !iMoved && !iCompare && iTool != EToolCrop && iTool != EToolCurves
        && aNow - iDownT > 350000)
        {
        iCompare = ETrue;
        iColourDirty = ETrue;
        more = ETrue;
        }
    return more || iDown;
    }

void CEditorScreen::Touch(TInt aFinger, TInt aType, const TPoint& aPt, TInt64 aT)
    {
    CGalView& v = iView;
    if (aFinger || iSaving) return;
    TInt y0 = ToolY();
    switch (aType)
        {
    case ETouchDown:
        {
        iDown = ETrue;
        iMoved = EFalse;
        iDownPt = aPt;
        iDownT = aT;
        iPressed = -1;
        iDialing = EFalse;
        iStripDrag = EFalse;
        if (aPt.iY < TopH())
            {
            iZone = EZoneTop;
            if (aPt.iX < v.U(80)) iPressed = 100;
            else if (aPt.iX > v.W() - v.U(80)) iPressed = 101;
            }
        else if (aPt.iY >= v.H() - TabsH()) iZone = EZoneTabs;
        else if (aPt.iY >= y0)
            {
            iZone = EZoneTool;
            TInt ry = aPt.iY - y0;
            TBool stripRow = (iTool == EToolLooks) || (ry < v.U(46) && iTool != EToolMix);
            if (stripRow) { iStripDrag = ETrue; iStrip.Down(aT, aPt.iX); }
            TInt lo, hi, px;
            TInt* val = RulerTarget(lo, hi, px);
            TInt rulerTop = iTool == EToolMix ? v.U(84) : v.U(70);
            if (val && ry >= rulerTop) { iDialing = ETrue; iDialStart = *val; }
            if (iTool == EToolCrop && ry >= v.U(46) && ry < rulerTop)
                {
                if (aPt.iX < v.U(64)) iPressed = 200;
                else if (aPt.iX > v.W() - v.U(64)) iPressed = 201;
                }
            }
        else
            {
            iZone = EZonePreview;
            if (iTool == EToolCrop) CropDown(aPt);
            else if (iTool == EToolCurves) CurveDown(aPt);
            }
        v.Redraw();
        }
        break;
    case ETouchMove:
        {
        if (!iDown) break;
        if (!iMoved && (Abs(aPt.iX - iDownPt.iX) > v.U(6) || Abs(aPt.iY - iDownPt.iY) > v.U(6))) iMoved = ETrue;
        if (!iMoved) break;
        if (iZone == EZoneTool)
            {
            if (iDialing)
                {
                TInt lo, hi, px;
                TInt* val = RulerTarget(lo, hi, px);
                TInt nv = rulerValue(iDialStart, aPt.iX - iDownPt.iX, Max(1, v.U(px)), lo, hi);
                if (val && nv != *val) { *val = nv; Changed(iTool == EToolCrop); }
                }
            else if (iStripDrag) { iStrip.Drag(aT, aPt.iX); v.Redraw(); }
            }
        else if (iZone == EZonePreview)
            {
            if (iTool == EToolCrop) CropMove(aPt);
            else if (iTool == EToolCurves) CurveMove(aPt);
            }
        }
        break;
    case ETouchUp:
        {
        iDown = EFalse;
        if (iCompare) { iCompare = EFalse; iColourDirty = ETrue; v.Redraw(); break; }
        if (iStripDrag && iMoved) iStrip.Up(aT, aPt.iX);
        if (iCropDrag) { iCropDrag = 0; Changed(EFalse); Commit(); break; }
        if (iMoved) { Commit(); iCurvePt = iTool == EToolCurves ? iCurvePt : -1; v.Redraw(); break; }
        // taps
        if (iZone == EZoneTop)
            {
            if (iPressed == 100 && aPt.iX < v.U(80)) { if (!Back()) v.Pop(ETransFade); }
            else if (iPressed == 101 && aPt.iX > v.W() - v.U(80)) Save();
            else if (Abs(aPt.iX - (v.W() / 2 - v.U(26))) < v.U(24))
                { EditRecipe r; if (iHist.undo(r)) { iR = r; Changed(ETrue); iEdited = EFalse; } }
            else if (Abs(aPt.iX - (v.W() / 2 + v.U(26))) < v.U(24))
                { EditRecipe r; if (iHist.redo(r)) { iR = r; Changed(ETrue); iEdited = EFalse; } }
            }
        else if (iZone == EZoneTabs) SetTool(aPt.iX * EToolCount / v.W());
        else if (iZone == EZoneTool)
            {
            TInt ry = aPt.iY - y0;
            switch (iTool)
                {
            case EToolLooks:
                {
                TInt ts = v.U(64), gap = v.U(10);
                TInt k = (aPt.iX - v.U(12) + iStrip.Pos()) / (ts + gap);
                if (k >= 0 && k < kLookCount && k != iR.look) { iR.look = k; Changed(EFalse); Commit(); }
                }
                break;
            case EToolAdjust:
                if (ry < v.U(46))
                    {
                    const TDesC* names[KDialCount];
                    for (TInt i = 0; i < KDialCount; i++) names[i] = KDials[i].name;
                    TInt k = ChipAt(aPt.iX, names, KDialCount);
                    if (k >= 0) iParam = k;
                    }
                else if (ry < v.U(70) && *DialPtr(iR, iParam))
                    { *DialPtr(iR, iParam) = 0; Changed(EFalse); Commit(); }   // tap the number: back to 0
                break;
            case EToolCrop:
                if (ry < v.U(46)) { TInt k = ChipAt(aPt.iX, KAspectNames, kAspectCount); if (k >= 0) SetAspect(k); }
                else if (iPressed == 200) Rotate();
                else if (iPressed == 201) Flip();
                else if (ry < v.U(70) && iR.straightenTenths) { iR.straightenTenths = 0; Changed(ETrue); Commit(); }
                break;
            case EToolCurves:
                if (ry < v.U(46)) { TInt k = ChipAt(aPt.iX, KChannelNames, 4); if (k >= 0) { iCurveCh = k; iCurvePt = -1; } }
                else if (ry > v.U(92) && aPt.iX > v.W() / 2 && CurCurve().n) { clearCurve(CurCurve()); Changed(EFalse); Commit(); }
                break;
            case EToolMix:
                if (ry < v.U(42)) iMixBand = Max(0, Min(kMixBands - 1, aPt.iX * kMixBands / v.W()));
                else if (ry < v.U(76)) iMixWhat = Max(0, Min(2, (aPt.iX - v.U(20)) * 3 / Max(1, v.W() - v.U(40))));
                else if (ry < v.U(88))
                    {
                    TInt lo, hi, px;
                    TInt* val = RulerTarget(lo, hi, px);
                    if (val && *val) { *val = 0; Changed(EFalse); Commit(); }
                    }
                break;
                }
            }
        else if (iZone == EZonePreview && iTool == EToolCurves) Commit();
        iPressed = -1;
        v.Redraw();
        }
        break;
        }
    // the chip row / looks strip can scroll as far as its content
    if (iTool == EToolLooks) iStrip.SetMax(Max(0, kLookCount * (v.U(64) + v.U(10)) + v.U(14) - v.W()));
    else
        {
        TInt n = 0;
        const TDesC* const* names = NULL;
        const TDesC* dn[KDialCount];
        if (iTool == EToolAdjust) { for (TInt i = 0; i < KDialCount; i++) dn[i] = KDials[i].name; names = dn; n = KDialCount; }
        else if (iTool == EToolCrop) { names = KAspectNames; n = kAspectCount; }
        else if (iTool == EToolCurves) { names = KChannelNames; n = 4; }
        TInt w = v.U(12);
        for (TInt i = 0; i < n; i++) w += ChipWidth(Name(names[i])) + v.U(8);
        iStrip.SetMax(Max(0, w + v.U(4) - v.W()));
        }
    }
