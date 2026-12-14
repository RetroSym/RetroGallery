#include "check.h"
#include "../core/imgops.h"
#include <stdlib.h>
#include <string.h>
using namespace gl;

static u32 px(int r, int g, int b) { return ((u32)r << 16) | ((u32)g << 8) | (u32)b; }

int main()
{
    // 3x2 image with distinct pixels
    u32 a[6] = { 1, 2, 3, 4, 5, 6 };   // row0: 1 2 3, row1: 4 5 6
    Image in = { a, 3, 2, 3 };
    u32 o[6];
    Image out = { o, 0, 0, 2 };
    rotate(in, out, 90);               // clockwise: rows become 4 1 / 5 2 / 6 3
    CHECK_INT(out.w, 2); CHECK_INT(out.h, 3);
    CHECK_INT(o[0], 4); CHECK_INT(o[1], 1); CHECK_INT(o[2], 5); CHECK_INT(o[5], 3);
    out.stride = 2;
    rotate(in, out, 270);              // 3 6 / 2 5 / 1 4
    CHECK_INT(o[0], 3); CHECK_INT(o[1], 6); CHECK_INT(o[4], 1); CHECK_INT(o[5], 4);
    out.stride = 3;
    rotate(in, out, 180);              // 6 5 4 / 3 2 1
    CHECK_INT(o[0], 6); CHECK_INT(o[5], 1); CHECK_INT(out.w, 3);
    out.stride = 2;
    rotate(in, out, -90);              // same as 270
    CHECK_INT(o[0], 3);
    CHECK_INT(out.w, 2);

    u32 f[6] = { 1, 2, 3, 4, 5, 6 };
    Image fi = { f, 3, 2, 3 };
    flipH(fi); CHECK_INT(f[0], 3); CHECK_INT(f[2], 1); CHECK_INT(f[4], 5);
    flipV(fi); CHECK_INT(f[0], 6); CHECK_INT(f[5], 1);

    int deg; bool mir;
    orientationOps(6, deg, mir); CHECK_INT(deg, 90); CHECK(!mir);
    orientationOps(8, deg, mir); CHECK_INT(deg, 270);
    orientationOps(2, deg, mir); CHECK_INT(deg, 0); CHECK(mir);
    orientationOps(0, deg, mir); CHECK_INT(deg, 0); CHECK(!mir);

    int x = -5, y = 2, w = 20, h = 100;
    CHECK(clampRect(10, 10, x, y, w, h));
    CHECK_INT(x, 0); CHECK_INT(w, 10); CHECK_INT(h, 8);
    x = 12; y = 0; w = 3; h = 3;
    CHECK(!clampRect(10, 10, x, y, w, h));

    // scale: flat colour stays flat; 2x down of a 2-colour checker gives the mean
    {
        static u32 big[64 * 64];
        for (int i = 0; i < 64 * 64; i++) big[i] = ((i / 64 + i % 64) & 1) ? px(200, 100, 0) : px(0, 100, 200);
        Image bi = { big, 64, 64, 64 };
        u32 sm[32 * 32];
        Image so = { sm, 32, 32, 32 };
        scaleBilinear(bi, 0, 0, 64, 64, so);
        u32 c = sm[5 * 32 + 5];
        CHECK(abs((int)((c >> 16) & 255) - 100) <= 2);
        CHECK(abs((int)(c & 255) - 100) <= 2);
        // up-scale a crop of a flat area
        for (int i = 0; i < 64 * 64; i++) big[i] = px(10, 20, 30);
        u32 up[100 * 50];
        Image uo = { up, 100, 50, 100 };
        scaleBilinear(bi, 10, 10, 20, 10, uo);
        CHECK_INT(up[0], px(10, 20, 30)); CHECK_INT(up[100 * 50 - 1], px(10, 20, 30));
    }

    // tables: identity leaves pixels alone
    {
        Adjust ad; clearAdjust(ad);
        CHECK(isIdentity(ad));
        ColorTable t; buildTable(ad, t);
        bool same = true;
        for (int i = 0; i < 256; i++) if (t.r[i] != i || t.g[i] != i || t.b[i] != i) same = false;
        CHECK(same);
        CHECK_INT(t.sat, 256);
        u32 p[2] = { px(12, 200, 99), px(255, 0, 128) };
        Image pi = { p, 2, 1, 2 };
        applyTable(pi, t, 0, 1);
        CHECK_INT(p[0], px(12, 200, 99)); CHECK_INT(p[1], px(255, 0, 128));
        // brightness up raises mid grey, stays monotonic and clamped
        ad.brightness = 50; buildTable(ad, t);
        CHECK(t.r[128] > 150);
        bool mono = true;
        for (int i = 1; i < 256; i++) if (t.r[i] < t.r[i - 1]) mono = false;
        CHECK(mono);
        CHECK_INT(t.r[255], 255);
        // contrast: mid stays, ends spread
        clearAdjust(ad); ad.contrast = 50; buildTable(ad, t);
        CHECK(abs(t.g[128] - 128) <= 1);
        CHECK(t.g[64] < 64 && t.g[192] > 192);
        // warmth: red up, blue down
        clearAdjust(ad); ad.warmth = 100; buildTable(ad, t);
        CHECK(t.r[100] > 100 && t.b[100] < 100);
        // saturation -100: grey
        clearAdjust(ad); ad.saturation = -100; buildTable(ad, t);
        p[0] = px(200, 50, 50);
        applyTable(pi, t, 0, 1);
        CHECK(((p[0] >> 16) & 255) == ((p[0] >> 8) & 255) && ((p[0] >> 8) & 255) == (p[0] & 255));
        // out-of-range values are limited
        clearAdjust(ad); ad.exposure = 1000; buildTable(ad, t);
        CHECK_INT(t.r[200], 255); CHECK(t.r[64] <= 129);
    }

    // vignette: centre unchanged, corner darker; works per strip
    {
        static u32 v[40 * 40];
        for (int i = 0; i < 40 * 40; i++) v[i] = px(200, 200, 200);
        Image vi = { v, 40, 40, 40 };
        applyVignette(vi, 100, 40, 40, 0, 0, 0, 20);
        applyVignette(vi, 100, 40, 40, 0, 0, 20, 40);
        CHECK(((v[20 * 40 + 20] >> 16) & 255) >= 198);
        CHECK(((v[0] >> 16) & 255) < 100);
        CHECK_INT(v[0], v[39 * 40 + 39]);
    }

    // sharpen: flat stays flat, an edge gains contrast
    {
        u32 s[9 * 3], d[9 * 3];
        for (int i = 0; i < 27; i++) s[i] = (i % 9) < 4 ? px(50, 50, 50) : px(150, 150, 150);
        Image si = { s, 9, 3, 9 }, di = { d, 0, 0, 9 };
        sharpen(si, di, 100);
        CHECK_INT(d[9 + 0], px(50, 50, 50));
        CHECK(((d[9 + 3] >> 16) & 255) < 50);
        CHECK(((d[9 + 4] >> 16) & 255) > 150);
    }

    // auto: a dull, dark picture gets more contrast and brightness
    {
        u32 hist[256]; memset(hist, 0, sizeof hist);
        for (int i = 40; i < 110; i++) hist[i] = 100;
        Adjust ad; autoAdjust(hist, ad);
        CHECK(ad.contrast > 30);
        CHECK(ad.brightness > 0);
        u32 empty[256]; memset(empty, 0, sizeof empty);
        autoAdjust(empty, ad); CHECK(isIdentity(ad));
        int mono;
        lookAdjust(kLookMono, 0, ad, mono); CHECK_INT(mono, 1);
        lookAdjust(kLookAuto, hist, ad, mono); CHECK(ad.contrast > 30); CHECK_INT(mono, 0);
        CHECK_STR(lookName(kLookSepia), "Sepia");
        u32 g[1] = { px(100, 150, 200) };
        Image gi = { g, 1, 1, 1 };
        applyMono(gi, 2, 0, 1);
        CHECK(((g[0] >> 16) & 255) > (g[0] & 255));
        // histogram counts every sampled pixel
        static u32 hp[16 * 16];
        for (int i = 0; i < 256; i++) hp[i] = px(255, 255, 255);
        Image hi = { hp, 16, 16, 16 };
        histogram(hi, hist, 2);
        CHECK_INT(hist[255], 64);
    }
    TEST_DONE("imgops");
}
