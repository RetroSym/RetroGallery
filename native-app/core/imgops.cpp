#include "imgops.h"
#include <string.h>

namespace gl {

static inline int clamp255(int v) { return v < 0 ? 0 : (v > 255 ? 255 : v); }
static inline u32 pack(int r, int g, int b) { return ((u32)r << 16) | ((u32)g << 8) | (u32)b; }

// ---- geometry
void rotate(const Image& in, Image& out, int deg)
{
    deg = ((deg % 360) + 360) % 360;
    int w = in.w, h = in.h;
    for (int y = 0; y < h; y++)
    {
        const u32* s = in.px + y * in.stride;
        for (int x = 0; x < w; x++)
        {
            int ox, oy;
            switch (deg)
            {
            case 90:  ox = h - 1 - y; oy = x; break;
            case 180: ox = w - 1 - x; oy = h - 1 - y; break;
            case 270: ox = y; oy = w - 1 - x; break;
            default:  ox = x; oy = y; break;
            }
            out.px[oy * out.stride + ox] = s[x];
        }
    }
    if (deg == 90 || deg == 270) { out.w = h; out.h = w; } else { out.w = w; out.h = h; }
}

void flipH(Image& img)
{
    for (int y = 0; y < img.h; y++)
    {
        u32* r = img.px + y * img.stride;
        for (int a = 0, b = img.w - 1; a < b; a++, b--) { u32 t = r[a]; r[a] = r[b]; r[b] = t; }
    }
}

void flipV(Image& img)
{
    for (int a = 0, b = img.h - 1; a < b; a++, b--)
    {
        u32* ra = img.px + a * img.stride;
        u32* rb = img.px + b * img.stride;
        for (int x = 0; x < img.w; x++) { u32 t = ra[x]; ra[x] = rb[x]; rb[x] = t; }
    }
}

void orientationOps(int o, int& deg, bool& mirror)
{
    // EXIF: 2 mirror, 3 rot180, 4 mirror+180, 5 mirror+270, 6 rot90, 7 mirror+90, 8 rot270
    static const int kDeg[9] = { 0, 0, 0, 180, 180, 270, 90, 90, 270 };
    static const bool kMir[9] = { false, false, true, false, true, true, false, true, false };
    if (o < 1 || o > 8) o = 1;
    deg = kDeg[o];
    mirror = kMir[o];
}

bool clampRect(int w, int h, int& x, int& y, int& cw, int& ch)
{
    if (x < 0) { cw += x; x = 0; }
    if (y < 0) { ch += y; y = 0; }
    if (x + cw > w) cw = w - x;
    if (y + ch > h) ch = h - y;
    return cw > 0 && ch > 0;
}

void scaleBilinear(const Image& in, int sx, int sy, int sw, int sh, Image& out)
{
    if (!clampRect(in.w, in.h, sx, sy, sw, sh) || out.w <= 0 || out.h <= 0) return;
    // 16.16 steps; sample at pixel centres
    i64 stepX = ((i64)sw << 16) / out.w, stepY = ((i64)sh << 16) / out.h;
    for (int oy = 0; oy < out.h; oy++)
    {
        i64 fy = ((i64)sy << 16) + stepY * oy + stepY / 2 - 0x8000;
        if (fy < ((i64)sy << 16)) fy = (i64)sy << 16;
        int y0 = (int)(fy >> 16), wy = (int)(fy & 0xffff) >> 8;
        int y1 = y0 + 1 < sy + sh ? y0 + 1 : y0;
        const u32* r0 = in.px + y0 * in.stride;
        const u32* r1 = in.px + y1 * in.stride;
        u32* o = out.px + oy * out.stride;
        for (int ox = 0; ox < out.w; ox++)
        {
            i64 fx = ((i64)sx << 16) + stepX * ox + stepX / 2 - 0x8000;
            if (fx < ((i64)sx << 16)) fx = (i64)sx << 16;
            int x0 = (int)(fx >> 16), wx = (int)(fx & 0xffff) >> 8;
            int x1 = x0 + 1 < sx + sw ? x0 + 1 : x0;
            u32 a = r0[x0], b = r0[x1], c = r1[x0], d = r1[x1];
            int res = 0;
            for (int sh8 = 0; sh8 <= 16; sh8 += 8)
            {
                int ca = (a >> sh8) & 255, cb = (b >> sh8) & 255, cc = (c >> sh8) & 255, cd = (d >> sh8) & 255;
                int top = ca * (256 - wx) + cb * wx, bot = cc * (256 - wx) + cd * wx;
                int v = (top * (256 - wy) + bot * wy + 32768) >> 16;
                res |= v << sh8;
            }
            o[ox] = (u32)res;
        }
    }
}

// ---- colour
// 2^(ev/100) * 256 for ev -200..200: 2^(whole stops) times 2^(frac) from a
// 1/100-stop table (256 * 2^(k/100), k = 0..99)
static int expGain(int ev)
{
    static u16 frac[100];
    static bool ready = false;
    if (!ready)
    {
        // 2^(1/100) = 1.006955550056719; build by repeated multiply in 16.16
        u32 v = 65536;
        for (int k = 0; k < 100; k++) { frac[k] = (u16)((v + 128) >> 8); v = (u32)(((u64)v * 65992u + 32768) >> 16); }
        ready = true;
    }
    int whole = ev >= 0 ? ev / 100 : -((-ev + 99) / 100);
    int f = ev - whole * 100;                 // 0..99
    int g = frac[f];                          // 256..509
    return whole >= 0 ? g << whole : g >> -whole;
}

void clearCurve(Curve& c) { c.n = 0; }

bool addCurvePoint(Curve& c, int x, int y)
{
    x = clamp255(x);
    y = clamp255(y);
    int i = 0;
    while (i < c.n && c.x[i] < x) i++;
    if (i < c.n && c.x[i] == x) { c.y[i] = (u8)y; return true; }
    if (c.n >= kCurveMaxPoints) return false;
    for (int k = c.n; k > i; k--) { c.x[k] = c.x[k - 1]; c.y[k] = c.y[k - 1]; }
    c.x[i] = (u8)x; c.y[i] = (u8)y; c.n++;
    return true;
}

void curveTable(const Curve& cIn, u8 out[256])
{
    // end points 0,0 and 255,255 unless the curve moves them
    int xs[kCurveMaxPoints + 2], ys[kCurveMaxPoints + 2], n = 0;
    if (!cIn.n || cIn.x[0] > 0) { xs[n] = 0; ys[n] = 0; n++; }
    for (int i = 0; i < cIn.n; i++) { xs[n] = cIn.x[i]; ys[n] = cIn.y[i]; n++; }
    if (xs[n - 1] < 255) { xs[n] = 255; ys[n] = 255; n++; }
    if (n == 2 && xs[0] == 0 && ys[0] == 0 && ys[1] == 255)
    {
        for (int i = 0; i < 256; i++) out[i] = (u8)i;
        return;
    }
    // Fritsch-Carlson monotone tangents, in fixed point (1/4096)
    int d[kCurveMaxPoints + 2], m[kCurveMaxPoints + 2];
    for (int i = 0; i + 1 < n; i++) d[i] = (ys[i + 1] - ys[i]) * 4096 / (xs[i + 1] - xs[i]);
    m[0] = d[0]; m[n - 1] = d[n - 2];
    for (int i = 1; i + 1 < n; i++)
    {
        if ((d[i - 1] > 0 && d[i] > 0) || (d[i - 1] < 0 && d[i] < 0))
        {
            // harmonic mean keeps the curve from overshooting
            i64 a = d[i - 1], b = d[i];
            m[i] = (int)(2 * a * b / (a + b));
        }
        else m[i] = 0;
    }
    for (int s = 0; s + 1 < n; s++)
    {
        int x0 = xs[s], x1 = xs[s + 1], h = x1 - x0;
        for (int x = x0; x <= x1; x++)
        {
            // Hermite basis with t = (x-x0)/h in 1/4096
            i64 t = (i64)(x - x0) * 4096 / h, t2 = t * t / 4096, t3 = t2 * t / 4096;
            i64 h00 = 2 * t3 - 3 * t2 + 4096, h10 = t3 - 2 * t2 + t, h01 = -2 * t3 + 3 * t2, h11 = t3 - t2;
            i64 v = (h00 * ys[s] * 4096 + h10 * h * m[s] + h01 * ys[s + 1] * 4096 + h11 * h * m[s + 1]) / (4096 * 4096);
            out[x] = (u8)clamp255((int)v);
        }
    }
    for (int x = 0; x < xs[0]; x++) out[x] = (u8)ys[0];
    for (int x = xs[n - 1] + 1; x < 256; x++) out[x] = (u8)ys[n - 1];
}

void clearAdjust(Adjust& a) { memset(&a, 0, sizeof a); }

bool isIdentity(const Adjust& a)
{
    return !a.brightness && !a.contrast && !a.saturation && !a.warmth && !a.tint && !a.exposure &&
           !a.highlights && !a.shadows && !a.vibrance && !a.vignette && !a.sharpen &&
           !a.curveRgb.n && !a.curveR.n && !a.curveG.n && !a.curveB.n;
}

static int lim(int v) { return v < -100 ? -100 : (v > 100 ? 100 : v); }

void buildTable(const Adjust& aIn, ColorTable& t)
{
    Adjust a = aIn;
    a.brightness = lim(a.brightness); a.contrast = lim(a.contrast); a.saturation = lim(a.saturation);
    a.warmth = lim(a.warmth); a.tint = lim(a.tint);
    a.highlights = lim(a.highlights); a.shadows = lim(a.shadows); a.vibrance = lim(a.vibrance);
    u8 cm[256], cr[256], cg[256], cb[256];
    curveTable(a.curveRgb, cm); curveTable(a.curveR, cr); curveTable(a.curveG, cg); curveTable(a.curveB, cb);
    // exposure in 1/100 stop: gain = 2^(ev) in 1/256, built from a table of
    // 2^(k/100) so no floating point is needed on the phone
    int ev = a.exposure < -200 ? -200 : (a.exposure > 200 ? 200 : a.exposure);
    int gain = expGain(ev);
    // contrast around mid grey: factor 0.25..2 (in 1/256)
    int cf = a.contrast >= 0 ? 256 + a.contrast * 256 / 100 : 256 + a.contrast * 192 / 100;
    int boost = a.brightness * 64 / 100;    // +-64 levels
    for (int i = 0; i < 256; i++)
    {
        int v = (i * gain) >> 8;
        // shadows lift the darks, highlights pull the brights (smooth weights)
        if (a.shadows)
        {
            int wgt = v < 128 ? (128 - v) * (128 - v) / 128 : 0;     // 0..128
            v += a.shadows * wgt / 200;
        }
        if (a.highlights)
        {
            int wgt = v > 128 ? (v - 128) * (v - 128) / 128 : 0;
            v += a.highlights * wgt / 200;
        }
        v = ((v - 128) * cf >> 8) + 128 + boost;
        v = clamp255(v);
        int r = v, g = v, b = v;
        // warmth: red up / blue down; tint: green down (magenta) / up
        r += a.warmth * 20 / 100; b -= a.warmth * 20 / 100;
        g += a.tint * 16 / 100;
        t.r[i] = cr[cm[clamp255(r)]]; t.g[i] = cg[cm[clamp255(g)]]; t.b[i] = cb[cm[clamp255(b)]];
    }
    t.sat = 256 + a.saturation * 256 / 100;   // 0 .. 512
    t.vib = a.vibrance;
}

void applyTable(Image& img, const ColorTable& t, int y0, int y1)
{
    if (y0 < 0) y0 = 0;
    if (y1 > img.h) y1 = img.h;
    bool satOn = t.sat != 256 || t.vib != 0;
    for (int y = y0; y < y1; y++)
    {
        u32* p = img.px + y * img.stride;
        for (int x = 0; x < img.w; x++)
        {
            u32 c = p[x];
            int r = t.r[(c >> 16) & 255], g = t.g[(c >> 8) & 255], b = t.b[c & 255];
            if (satOn)
            {
                int l = (r * 77 + g * 150 + b * 29) >> 8;
                int s = t.sat;
                if (t.vib)
                {
                    // vibrance acts more on dull colours
                    int mx = r > g ? (r > b ? r : b) : (g > b ? g : b);
                    int mn = r < g ? (r < b ? r : b) : (g < b ? g : b);
                    int dull = 255 - (mx - mn);                       // 0..255
                    s += t.vib * dull / 100;
                }
                if (s < 0) s = 0;
                r = clamp255(l + (((r - l) * s) >> 8));
                g = clamp255(l + (((g - l) * s) >> 8));
                b = clamp255(l + (((b - l) * s) >> 8));
            }
            p[x] = pack(r, g, b);
        }
    }
}

void applyVignette(Image& img, int amount, int fullW, int fullH, int offX, int offY, int y0, int y1)
{
    if (!amount || fullW <= 0 || fullH <= 0) return;
    if (y0 < 0) y0 = 0;
    if (y1 > img.h) y1 = img.h;
    // doubled coordinates put the centre between pixels, so corners match
    i64 cx = fullW - 1, cy = fullH - 1;
    i64 maxD = cx * cx + cy * cy;
    if (!maxD) return;
    for (int y = y0; y < y1; y++)
    {
        u32* p = img.px + y * img.stride;
        i64 dy = 2 * (i64)(y + offY) - cy;
        for (int x = 0; x < img.w; x++)
        {
            i64 dx = 2 * (i64)(x + offX) - cx;
            int d = (int)(((dx * dx + dy * dy) << 8) / maxD);      // 0..256
            int f = 256 - amount * d * d / (256 * 100) * 3 / 4;   // darkens corners up to 75 %
            if (amount < 0) f = 256 + (-amount) * d * d / (256 * 100) / 2;
            u32 c = p[x];
            int r = clamp255((int)((c >> 16) & 255) * f >> 8);
            int g = clamp255((int)((c >> 8) & 255) * f >> 8);
            int b = clamp255((int)(c & 255) * f >> 8);
            p[x] = pack(r, g, b);
        }
    }
}

void sharpen(const Image& in, Image& out, int amount)
{
    if (amount < 0) amount = 0;
    if (amount > 100) amount = 100;
    for (int y = 0; y < in.h; y++)
    {
        const u32* rm = in.px + (y > 0 ? y - 1 : y) * in.stride;
        const u32* r = in.px + y * in.stride;
        const u32* rp = in.px + (y + 1 < in.h ? y + 1 : y) * in.stride;
        u32* o = out.px + y * out.stride;
        for (int x = 0; x < in.w; x++)
        {
            int xm = x > 0 ? x - 1 : x, xp = x + 1 < in.w ? x + 1 : x;
            int res = 0;
            for (int s = 0; s <= 16; s += 8)
            {
                int c = (r[x] >> s) & 255;
                int blur = (((rm[xm] >> s) & 255) + 2 * ((rm[x] >> s) & 255) + ((rm[xp] >> s) & 255) +
                            2 * ((r[xm] >> s) & 255) + 4 * c + 2 * ((r[xp] >> s) & 255) +
                            ((rp[xm] >> s) & 255) + 2 * ((rp[x] >> s) & 255) + ((rp[xp] >> s) & 255) + 8) >> 4;
                int v = clamp255(c + (c - blur) * amount * 2 / 100);
                res |= v << s;
            }
            o[x] = (u32)res;
        }
    }
    out.w = in.w; out.h = in.h;
}

// ---- looks
const char* lookName(int l)
{
    static const char* kNames[kLookCount] = { "Original", "Auto", "Vivid", "Warm", "Cool", "Mono", "Sepia", "Fade", "Drama" };
    return l >= 0 && l < kLookCount ? kNames[l] : "";
}

void histogram(const Image& img, u32 hist[256], int step)
{
    memset(hist, 0, 256 * sizeof(u32));
    if (step < 1) step = 1;
    for (int y = 0; y < img.h; y += step)
    {
        const u32* p = img.px + y * img.stride;
        for (int x = 0; x < img.w; x += step)
        {
            u32 c = p[x];
            hist[(((c >> 16) & 255) * 77 + ((c >> 8) & 255) * 150 + (c & 255) * 29) >> 8]++;
        }
    }
}

void autoAdjust(const u32 hist[256], Adjust& a)
{
    clearAdjust(a);
    u64 total = 0;
    for (int i = 0; i < 256; i++) total += hist[i];
    if (!total) return;
    // 0.5 % clip points
    u64 clip = total / 200, acc = 0;
    int lo = 0, hi = 255;
    for (int i = 0; i < 256; i++) { acc += hist[i]; if (acc > clip) { lo = i; break; } }
    acc = 0;
    for (int i = 255; i >= 0; i--) { acc += hist[i]; if (acc > clip) { hi = i; break; } }
    u64 sum = 0;
    for (int i = 0; i < 256; i++) sum += (u64)hist[i] * i;
    int mean = (int)(sum / total);
    int range = hi - lo;
    if (range < 16) range = 16;
    // stretch: contrast factor 255/range, centred by brightness
    int c = (255 * 100 / range) - 100;                 // percent above 1.0
    a.contrast = c > 60 ? 60 : (c < 0 ? 0 : c);
    a.brightness = (128 - mean) * 100 / 64 / 3;        // gentle pull toward mid grey
    if (a.brightness > 40) a.brightness = 40;
    if (a.brightness < -40) a.brightness = -40;
    if (lo > 20) a.shadows = -20;
    if (hi < 230) a.highlights = 20;
    a.vibrance = 15;
}

void lookAdjust(int look, const u32* hist, Adjust& a, int& mono)
{
    clearAdjust(a);
    mono = 0;
    switch (look)
    {
    case kLookAuto:  if (hist) autoAdjust(hist, a); break;
    case kLookVivid: a.saturation = 35; a.contrast = 15; a.vibrance = 20; break;
    case kLookWarm:  a.warmth = 45; a.saturation = 10; break;
    case kLookCool:  a.warmth = -45; a.tint = -5; break;
    case kLookMono:  mono = 1; a.contrast = 20; break;
    case kLookSepia: mono = 2; a.contrast = 10; break;
    case kLookFade:  a.contrast = -35; a.saturation = -30; a.brightness = 10; break;
    case kLookDrama: a.contrast = 45; a.shadows = 25; a.highlights = -30; a.saturation = -10; a.vignette = 40; break;
    default: break;
    }
}

void applyMono(Image& img, int mono, int y0, int y1)
{
    if (!mono) return;
    if (y0 < 0) y0 = 0;
    if (y1 > img.h) y1 = img.h;
    for (int y = y0; y < y1; y++)
    {
        u32* p = img.px + y * img.stride;
        for (int x = 0; x < img.w; x++)
        {
            u32 c = p[x];
            int l = (((c >> 16) & 255) * 77 + ((c >> 8) & 255) * 150 + (c & 255) * 29) >> 8;
            if (mono == 2) p[x] = pack(clamp255(l + 38), clamp255(l + 14), clamp255(l - 22));
            else p[x] = pack(l, l, l);
        }
    }
}

}  // namespace gl
