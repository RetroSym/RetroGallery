// host test of core/media (library, albums, index file, grid layout, labels)
#include "check.h"
#include "../core/media.h"
using namespace gl;

static int W(const char* s, wch* out) { int n = 0; while (s[n]) { out[n] = (wch)(unsigned char)s[n]; n++; } out[n] = 0; return n; }

static int add(Library& L, const char* folder, const char* name, int y, int m, int d, int hh, int kind = -1, u32 size = 1000)
{
    wch f[128], nm[64];
    int fl = W(folder, f), nl = W(name, nm);
    MediaItem it;
    memset(&it, 0, sizeof(it));
    it.folder = L.addFolder(f, fl);
    it.year = (u16)y; it.month = (u8)m; it.day = (u8)d;
    it.time = ((i64)daysFromCivil(y, m, d) * 24 + hh) * 3600 * 1000000LL;
    it.size = size;
    it.kind = (u8)(kind >= 0 ? kind : kindFromName(nm, nl));
    return L.addItem(it, nm, nl);
}

static bool nameIs(const Library& L, int i, const char* s)
{
    wch t[64];
    int n = W(s, t);
    const wch* nm = L.name(i);
    return wcmpNoCase(nm, wlen(nm), t, n) == 0;
}

int main()
{
    wch t[64];
    CHECK_INT(kindFromName(t, W("IMG_001.JPG", t)), kPhoto);
    CHECK_INT(kindFromName(t, W("a.jpeg", t)), kPhoto);
    CHECK_INT(kindFromName(t, W("clip.Mp4", t)), kVideo);
    CHECK_INT(kindFromName(t, W("x.3gp", t)), kVideo);
    CHECK_INT(kindFromName(t, W("song.mp3", t)), -1);
    CHECK_INT(kindFromName(t, W("noext", t)), -1);

    Library L;
    add(L, "E:\\Images\\201212\\201212A0\\", "20121214001.jpg", 2026, 12, 14, 9);
    add(L, "E:\\Images\\201212\\201212A0\\", "20121214002.jpg", 2026, 12, 14, 10);
    add(L, "E:\\Images\\201211\\201211A0\\", "20121101001.jpg", 2026, 11, 1, 8);
    add(L, "E:\\Videos\\201212\\", "20121213001.mp4", 2026, 12, 13, 20);
    add(L, "E:\\WhatsApp\\Images\\", "IMG-1.jpg", 2026, 12, 14, 12);
    add(L, "C:\\Data\\Images\\Screenshots\\", "shot.png", 2025, 1, 5, 7);
    add(L, "F:\\Images\\", "old.jpg", 2024, 6, 2, 7);
    add(L, "C:\\Data\\Images\\", "c.jpg", 2024, 6, 1, 7);
    CHECK_INT(L.count(), 8);
    CHECK_INT(L.folders(), 7);
    L.sort();
    CHECK(nameIs(L, 0, "IMG-1.jpg"));                 // newest first
    CHECK(nameIs(L, 1, "20121214002.jpg"));
    CHECK(nameIs(L, 2, "20121214001.jpg"));
    CHECK(nameIs(L, 3, "20121213001.mp4"));
    CHECK(nameIs(L, 7, "c.jpg"));
    // find, path
    {
        wch f[64], n[64];
        int fl = W("e:\\images\\201212\\201212a0\\", f), nl = W("20121214001.JPG", n);
        CHECK_INT(L.find(f, fl, n, nl), 2);
        nl = W("missing.jpg", n);
        CHECK_INT(L.find(f, fl, n, nl), -1);
        wch p[128];
        int pl = L.path(3, p, 128);
        wch want[128];
        int wl = W("E:\\Videos\\201212\\20121213001.mp4", want);
        CHECK(pl == wl && wcmpNoCase(p, pl, want, wl) == 0);
        CHECK_INT(L.path(3, p, 10), -1);
    }
    // keys: the same path with another size is another thumbnail
    CHECK(L.key(0) != L.key(1));
    {
        u64 k = L.key(2), pk = L.pathKey(2);
        L.item(2).size = 5;
        CHECK(L.key(2) != k);
        CHECK(L.pathKey(2) == pk);
        L.item(2).size = 1000;
    }
    // albums: camera folders (images and videos) merge into "Camera", two "Images" folders merge
    {
        Vec<Album> al;
        L.albums(al);
        CHECK_INT(al.size(), 4);       // Camera, Images (WhatsApp), Screenshots, Images (F:, C:) ...
        int cam = -1, imgs = -1;
        for (int a = 0; a < al.size(); a++)
        {
            const wch* nm = L.albumName(al[a].id);
            if (wcmpNoCase(nm, wlen(nm), t, W("Camera", t)) == 0) cam = a;
        }
        CHECK(cam >= 0);
        if (cam >= 0)
        {
            CHECK_INT(al[cam].count, 4);
            CHECK_INT(al[cam].videos, 1);
            CHECK_INT(al[cam].cover, 1);
        }
        // F:\Images\ and C:\Data\Images\ make one "Images" album; E:\WhatsApp\Images\ is "WhatsApp"
        for (int a = 0; a < al.size(); a++)
        {
            const wch* nm = L.albumName(al[a].id);
            if (wcmpNoCase(nm, wlen(nm), t, W("Images", t)) == 0) imgs = a;
        }
        CHECK(imgs >= 0);
        if (imgs >= 0) { CHECK_INT(al[imgs].count, 2); CHECK_INT(al[imgs].cover, 6); }
        int wa = -1;
        for (int a = 0; a < al.size(); a++)
        {
            const wch* nm = L.albumName(al[a].id);
            if (wcmpNoCase(nm, wlen(nm), t, W("WhatsApp", t)) == 0) wa = a;
        }
        CHECK(wa >= 0);
        if (wa >= 0) { CHECK_INT(al[wa].count, 1); CHECK_INT(al[wa].cover, 0); }
        CHECK(al[0].newest >= al[1].newest);
        Vec<int> v;
        L.listAlbum(al[cam].id, v);
        CHECK_INT(v.size(), 4);
    }
    // view lists
    {
        Vec<int> v;
        L.listAll(v);
        CHECK_INT(v.size(), 8);
        L.listAll(v, kVideo);
        CHECK_INT(v.size(), 1);
        L.item(5).flags |= kFlagFav;
        L.listFlags(kFlagFav, v);
        CHECK_INT(v.size(), 1);
        CHECK_INT(v[0], 5);
    }
    // save / load round trip
    {
        L.item(1).w = 7152; L.item(1).h = 5368; L.item(3).durMs = 42000;
        Vec<u8> buf;
        CHECK(L.save(buf));
        Library M;
        CHECK(M.load(buf.data(), buf.size()));
        CHECK_INT(M.count(), 8);
        CHECK(nameIs(M, 1, "20121214002.jpg"));
        CHECK_INT(M.item(1).w, 7152);
        CHECK_INT(M.item(3).durMs, 42000);
        CHECK_INT(M.item(5).flags, kFlagFav);
        CHECK(M.key(4) == L.key(4));
        CHECK_INT(M.albumCount(), L.albumCount());
        wch f[64], n[64];
        int fl = W("F:\\Images\\", f), nl = W("old.jpg", n);
        CHECK_INT(M.find(f, fl, n, nl), 6);
        // corruption is refused
        buf[40] ^= 1;
        CHECK(!M.load(buf.data(), buf.size()));
        CHECK_INT(M.count(), 0);
        CHECK(!M.load(buf.data(), 10));
        // carry: a rescan knows nothing of favourites / sizes
        Library N;
        add(N, "C:\\Data\\Images\\Screenshots\\", "shot.png", 2025, 1, 5, 7);
        add(N, "E:\\Images\\201212\\201212A0\\", "20121214002.jpg", 2026, 12, 14, 10);
        add(N, "E:\\Videos\\201212\\", "20121213001.mp4", 2026, 12, 13, 20, -1, 999);   // changed size
        N.sort();
        N.carryFrom(L);
        CHECK_INT(N.item(0).w, 7152);
        CHECK_INT(N.item(1).durMs, 0);
        CHECK_INT(N.item(2).flags, kFlagFav);
        // remove
        int rm[1] = { 1 };
        N.removeItems(rm, 1);
        CHECK_INT(N.count(), 2);
        CHECK(nameIs(N, 1, "shot.png"));
        CHECK(N.find(f, W("C:\\Data\\Images\\Screenshots\\", f), n, W("shot.png", n)) == 1);
    }
    // hidden: out of every view and album count, only in the Hidden list
    {
        Vec<int> v, h;
        L.listAll(v);
        int all = v.size();
        L.item(4).flags |= kFlagHidden;
        L.listAll(v); CHECK_INT(v.size(), all - 1);
        L.listFlags(kFlagHidden, h); CHECK_INT(h.size(), 1); CHECK_INT(h[0], 4);
        Vec<Album> al; L.albums(al);
        int total = 0; for (int a = 0; a < al.size(); a++) total += al[a].count;
        CHECK_INT(total, all - 1);
        L.item(4).flags &= ~kFlagHidden;
    }
    // layout: 360 px, 4 columns, gap 2, header 40
    {
        Vec<int> v;
        L.listAll(v);
        GridLayout g;
        g.build(L, v.data(), v.size(), 360, 4, 2, 40, kGroupDay, 52, 60);
        CHECK_INT(g.cell(), 88);
        // days: 14 Dec (3), 13 Dec (1), 1 Nov (1), 5 Jan 2025 (1), 2 Jun 2024 (1), 1 Jun 2024 (1)
        CHECK_INT(g.sections(), 6);
        CHECK_INT(g.section(0).count, 3);
        CHECK_INT(g.section(0).y, 52);
        CHECK_INT(g.section(0).h, 40 + 90);
        CHECK_INT(g.section(1).y, 52 + 130);
        CHECK_INT(g.section(1).videos, 1);
        CHECK_INT(g.total(), 52 + 6 * 130 + 60);
        int x, y, w, h;
        g.cellRect(2, x, y, w, h);
        CHECK_INT(x, 1 + 2 * 90);
        CHECK_INT(y, 52 + 40);
        CHECK_INT(w, 88);
        CHECK_INT(g.hit(x + 5, y + 5), 2);
        CHECK_INT(g.hit(x + 5, 60), -1);                // header
        CHECK_INT(g.hit(1 + 3 * 90 + 10, y + 5), -1);   // empty 4th cell
        CHECK_INT(g.hit(x + 89, y + 5), -1);            // gap
        CHECK_INT(g.hit(10, 52 + 130 + 45), 3);
        int a, b;
        CHECK(g.range(0, 100, a, b));
        CHECK_INT(a, 0); CHECK_INT(b, 2);
        CHECK(g.range(100, 300, a, b));
        CHECK_INT(a, 0); CHECK_INT(b, 3);   // inclusive: cell 3 is the 13 Dec video
        CHECK(!g.range(0, 60, a, b));                  // only padding and the first header
        CHECK_INT(g.sectionAt(52 + 130 + 1), 1);
        CHECK_INT(g.yOf(3), 52 + 130 + 40);
        // months
        g.build(L, v.data(), v.size(), 360, 4, 2, 40, kGroupMonth);
        CHECK_INT(g.sections(), 4);
        CHECK_INT(g.section(0).count, 4);
        // 13 items in one section: 4 rows
        Library B;
        for (int i = 0; i < 13; i++) { char nm[24]; snprintf(nm, sizeof nm, "b%02d.jpg", i); add(B, "E:\\B\\", nm, 2026, 3, 3, i); }
        B.sort();
        B.listAll(v);
        g.build(B, v.data(), v.size(), 360, 4, 2, 40, kGroupNone);
        CHECK_INT(g.sections(), 1);
        CHECK_INT(g.section(0).h, 4 * 90);
        CHECK_INT(g.hit(5, 3 * 90 + 5), 12);
        CHECK(g.range(3 * 90, 3 * 90 + 10, a, b));
        CHECK_INT(a, 12); CHECK_INT(b, 12);
        // 3 columns
        g.build(B, v.data(), v.size(), 360, 3, 2, 40, kGroupNone);
        CHECK_INT(g.cell(), 118);
    }
    // labels
    {
        char o[40];
        Section s;
        memset(&s, 0, sizeof(s));
        s.year = 2026; s.month = 12; s.day = 14;
        sectionLabel(s, kGroupDay, 2026, 12, 14, o, sizeof(o)); CHECK_STR(o, "Today");
        sectionLabel(s, kGroupDay, 2026, 12, 15, o, sizeof(o)); CHECK_STR(o, "Yesterday");
        sectionLabel(s, kGroupDay, 2026, 12, 20, o, sizeof(o)); CHECK_STR(o, "Mon, 14 Dec");
        s.year = 2025; s.month = 1; s.day = 5;
        sectionLabel(s, kGroupDay, 2026, 12, 20, o, sizeof(o)); CHECK_STR(o, "5 Jan 2025");
        sectionLabel(s, kGroupMonth, 2026, 12, 20, o, sizeof(o)); CHECK_STR(o, "January 2025");
        s.year = 2026; s.month = 1; s.day = 1;
        sectionLabel(s, kGroupDay, 2026, 1, 1, o, sizeof(o)); CHECK_STR(o, "Today");
        sectionLabel(s, kGroupDay, 2026, 1, 2, o, sizeof(o)); CHECK_STR(o, "Yesterday");
        s.year = 2025; s.month = 12; s.day = 31;
        sectionLabel(s, kGroupDay, 2026, 1, 1, o, sizeof(o)); CHECK_STR(o, "Yesterday");
        sectionLabel(s, kGroupDay, 2026, 1, 1, o, 6); CHECK_STR(o, "Yeste");
        CHECK_INT(weekday(2026, 12, 14), 0);
        CHECK_INT(weekday(2000, 1, 1), 5);
        CHECK_INT(daysFromCivil(1970, 1, 1), 0);
        formatSize(31 * 1024 * 1024 + 400 * 1024, o, sizeof(o)); CHECK_STR(o, "31 MB");
        formatSize(1258291, o, sizeof(o)); CHECK_STR(o, "1.2 MB");
        formatSize(500, o, sizeof(o)); CHECK_STR(o, "500 B");
        formatSize(3ULL * 1024 * 1024 * 1024 / 2, o, sizeof(o)); CHECK_STR(o, "1.5 GB");
        formatDuration(42000, o, sizeof(o)); CHECK_STR(o, "0:42");
        formatDuration(725400, o, sizeof(o)); CHECK_STR(o, "12:05");
        formatDuration(3753000, o, sizeof(o)); CHECK_STR(o, "1:02:33");
    }
    TEST_DONE("media");
}
