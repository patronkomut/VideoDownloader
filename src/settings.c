// VideoDownloader - Ayarlar sayfası: solda bölümler, sağda her satırda tek bir ayar
#include "common.h"

enum { K_HEAD, K_TOGGLE, K_CHOICE, K_BUTTON };
enum { A_LANG = 1, A_THEME, A_REPORT, A_REPORTDIR, A_UPDATE, A_AUTOUPD, A_YTDLP,
       A_PAR, A_COMPAT, A_AV1, A_SHRINK, A_SPONSOR, A_BAR0 = 20,
       A_SESSION = 30, A_LOGIN, A_COOKIES, A_FORGET,
       A_RFMT = 40, A_RSHRINK, A_RBUF, A_RASK, A_RMIN };
typedef struct { int kind, act; BOOL on, off; wchar_t label[96], desc[220], value[96]; int y, h; } Row;   // off: kullanılamıyor

static HWND W;
static Row rows[16];
static int nrows, section, scroll, total, hover = -1, navHover = -1, focus = -1;
static const wchar_t *SECTIONS[] = { L"Genel", L"İndirme", L"Siteler ve giriş", L"Ekran kaydı", L"Güncelleme ve destek" };
#define NSEC ((int)ARRAYSIZE(SECTIONS))
#define NAV_W S(240)

static Row *Add(int kind, int act, const wchar_t *label, const wchar_t *desc) {
    Row *r = &rows[nrows < (int)ARRAYSIZE(rows) ? nrows++ : nrows - 1];
    memset(r, 0, sizeof(*r));
    r->kind = kind; r->act = act;
    lstrcpynW(r->label, label, ARRAYSIZE(r->label));
    if (desc) lstrcpynW(r->desc, desc, ARRAYSIZE(r->desc));
    return r;
}
static void Toggle(int act, const wchar_t *label, const wchar_t *desc, BOOL on) { Add(K_TOGGLE, act, label, desc)->on = on; }
static Row *Valued(int kind, int act, const wchar_t *label, const wchar_t *desc, const wchar_t *value) {
    Row *r = Add(kind, act, label, desc);
    lstrcpynW(r->value, value, ARRAYSIZE(r->value));
    return r;
}
static void Build(void) {
    static const wchar_t *report[] = { L"Göndermeden önce sor", L"Sormadan gönder", L"Gönderme" };
    static const wchar_t *compat[] = { L"Otomatik", L"Uyumlu (H.264)", L"En küçük (AV1)" };
    static const wchar_t *bar[] = { L"Kalite", L"Tür", L"Altyazı", L"Kayıt yeri" };
    static const int barBit[] = { 2, 0, 3, 4 };
    wchar_t t[128];
    nrows = 0;
    switch (section) {
    case 0:
        // Yanlışlıkla başka dile geçen biri de bulabilsin diye "Language" her dilde yazılır.
        if (!lstrcmpW(LangCode(LangCur()), L"en")) lstrcpyW(t, L"Language"); else _snwprintf(t, 127, L"%ls / Language", TR(L"Dil"));
        t[127] = 0;
        Valued(K_CHOICE, A_LANG, t, NULL, LangNative(LangCur()));
        Valued(K_CHOICE, A_THEME, TR(L"Tema"), NULL, ThemeName(ThemeNow()));
        Add(K_HEAD, 0, TR(L"İndirme çubuğunda göster"), NULL);
        for (int i = 0; i < 4; i++) Toggle(A_BAR0 + i, TR(bar[i]), NULL, ToolbarVisible(barBit[i]));
        break;
    case 1:
        _snwprintf(t, 127, L"%d", DlOption(DO_PARALLEL));
        Valued(K_CHOICE, A_PAR, TR(L"Aynı anda indirilecek video"), NULL, t);
        Valued(K_CHOICE, A_COMPAT, TR(L"Video biçimi"), TR(L"Otomatik: bu bilgisayarın açabildiği en küçük dosya."), TR(compat[DlOption(DO_COMPAT)]));
        if (!SysCodec(1)) Valued(K_BUTTON, A_AV1, TR(L"Windows için AV1 desteği"), TR(L"AV1 videolar Windows'un kendi oynatıcısında da açılır. Ücretsizdir."), TR(L"Ekle"));
        Toggle(A_SHRINK, TR(L"İndirince küçült"), DlCompat() ? TR(L"Uyumlu biçim kullanılırken kapalıdır.") : TR(L"Arka planda AV1'e çevirir, zaten küçük olanlara dokunmaz."), DlOption(DO_SHRINK) && !DlCompat());
        rows[nrows - 1].off = DlCompat();
        Toggle(A_SPONSOR, TR(L"Sponsor bölümlerini çıkar"), TR(L"YouTube videolarındaki reklam bölümleri kesilir (SponsorBlock)."), DlOption(DO_SPONSOR));
        break;
    case 2:
        Toggle(A_SESSION, TR(L"Tarayıcıdaki girişi kullan"), TR(L"Giriş isteyen videolarda Firefox, Edge ya da Chrome'daki oturumun kullanılır."), DlOption(DO_SESSION));
        Valued(K_BUTTON, A_LOGIN, TR(L"Siteye giriş yap"), TR(L"Program içi tarayıcı açılır. Giriş bilgilerin bu bilgisayarda kalır."), TR(L"Giriş yap"));
        Valued(K_BUTTON, A_COOKIES, TR(L"Oturum dosyası yükle"), L"cookies.txt", TR(L"Dosya seç"));
        Valued(K_BUTTON, A_FORGET, TR(L"Kayıtlı girişleri unut"), NULL, TR(L"Unut"))->off = !DlOption(DO_HASLOGIN);
        break;
    case 3:
        Valued(K_CHOICE, A_RFMT, TR(L"Dosya biçimi"), TR(L"Otomatik en küçük dosyayı verir. H.264 her cihazda açılır ama yaklaşık 2 kat büyüktür."), RecOption(RO_H264) ? L"H.264" : TR(L"Otomatik"));
        Toggle(A_RSHRINK, TR(L"Kayıt bitince küçült"), TR(L"Arka planda çalışır, kayıt ve oyun sırasında bekler."), RecOption(RO_SHRINK));
        Toggle(A_RBUF, TR(L"Anlık tekrar"), TR(L"F8'e basınca son 30 saniye kaydedilir. Bunun için arka planda sürekli hazır bekler."), RecOption(RO_REPLAY));
        Toggle(A_RASK, TR(L"Kayıt bitince yerini ve adını sor"), TR(L"Kapalıyken kayıtlar doğrudan kayıt klasörüne kaydedilir."), RecOption(RO_ASK));
        Toggle(A_RMIN, TR(L"Kayıt başlayınca pencereyi küçült"), NULL, RecOption(RO_MINIMIZE));
        break;
    default:
        _snwprintf(t, 127, L"%ls %ls", APP_NAME, APP_VERSION); t[127] = 0;
        Valued(K_BUTTON, A_UPDATE, t, TR(L"Bu, bilgisayarında kurulu olan sürüm."), TR(L"Yeni sürüm ara"))->off = !UpdAvailable();
        Toggle(A_AUTOUPD, TR(L"Güncellemeleri otomatik denetle"), TR(L"Yeni sürüm çıkınca önce sana sorulur."), GetSettingInt(L"OtoGuncelle", 1));
        rows[nrows - 1].off = !UpdAvailable();
        Valued(K_BUTTON, A_YTDLP, TR(L"İndirme aracı (yt-dlp)"), TR(L"Bir site indirmemeye başlarsa önce bunu güncelle."), TR(L"Güncelle"))->off = !g_ready || g_updating || DlActiveCount();
        { int a = GetSettingInt(L"HataRaporu", 0); if (a < 0 || a > 2) a = 0;
          Valued(K_CHOICE, A_REPORT, TR(L"Hata raporları"), TR(L"Program çökerse geliştiriciye gönderilen teknik bilgi."), TR(report[a])); }
        Valued(K_BUTTON, A_REPORTDIR, TR(L"Hata raporları klasörünü aç"), NULL, TR(L"Klasörü aç"));
    }
}

static void Content(int w, RECT *r) {
    int cw = w - NAV_W - S(80); if (cw > S(760)) cw = S(760); if (cw < S(200)) cw = S(200);
    r->left = NAV_W + S(40); r->right = r->left + cw;
}
static int ButtonWidth(HDC dc, const Row *r) {
    SIZE z; SelectObject(dc, g_fNorm); GetTextExtentPoint32W(dc, r->value, (int)wcslen(r->value), &z);
    return z.cx + (r->kind == K_CHOICE ? S(50) : S(32));
}
static int DescRight(HDC dc, const Row *r, int right) { return right - S(28) - (r->kind == K_TOGGLE ? S(44) : r->kind == K_HEAD ? 0 : ButtonWidth(dc, r)); }
static void Measure(HDC dc, int w) {
    RECT c; Content(w, &c);
    int y = S(84);
    for (int i = 0; i < nrows; i++) {
        Row *r = &rows[i];
        if (r->kind == K_HEAD) { y += S(14); r->y = y; r->h = S(32); y += r->h; continue; }
        r->y = y; r->h = S(52);
        if (r->desc[0]) {
            RECT d = { c.left + S(18), 0, DescRight(dc, r, c.right), 0 };
            SelectObject(dc, g_fSmall);
            DrawTextW(dc, r->desc, -1, &d, DT_CALCRECT | DT_WORDBREAK | DT_NOPREFIX);
            r->h = S(48) + d.bottom;
        }
        y += r->h + S(6);
    }
    total = y + S(24);
}
static void Refresh(void) {
    if (!W) return;
    Build();
    RECT cr; GetClientRect(W, &cr);
    HDC dc = GetDC(W); Measure(dc, cr.right); ReleaseDC(W, dc);
    int most = total - cr.bottom; if (most < 0) most = 0;
    if (scroll > most) scroll = most; if (scroll < 0) scroll = 0;
    SCROLLINFO si = { sizeof(si), SIF_RANGE | SIF_PAGE | SIF_POS, 0, total - 1, (UINT)cr.bottom, scroll, 0 };
    SetScrollInfo(W, SB_VERT, &si, TRUE);
    InvalidateRect(W, NULL, FALSE);
}
static void Paint(HWND h) {
    PAINTSTRUCT ps; HDC dc0 = BeginPaint(h, &ps);
    RECT cr; GetClientRect(h, &cr);
    HDC dc = CreateCompatibleDC(dc0); HBITMAP bm = CreateCompatibleBitmap(dc0, cr.right, cr.bottom); HGDIOBJ old = SelectObject(dc, bm);
    FillRect(dc, &cr, g_brBg); SetBkMode(dc, TRANSPARENT);
    RECT c; Content(cr.right, &c);
    TextAt(dc, c.left, S(28) - scroll, TR(SECTIONS[section]), g_fTitle, C_WHITE);
    for (int i = 0; i < nrows; i++) {
        Row *r = &rows[i];
        RECT b = { c.left, r->y - scroll, c.right, r->y - scroll + r->h };
        if (b.bottom < 0 || b.top > cr.bottom) continue;
        if (r->kind == K_HEAD) { TextAt(dc, b.left, b.top, r->label, g_fSemi, C_GRAY); continue; }
        BOOL hot = i == hover && !r->off;
        COLORREF fg = r->off ? C_GRAY : C_WHITE;
        if (i == focus && GetFocus() == h) { RECT f = b; InflateRect(&f, S(2), S(2)); FillRound(dc, &f, C_GREEN, S(10)); }
        FillRound(dc, &b, hot ? C_PANEL2 : C_PANEL, S(8));
        int right = DescRight(dc, r, b.right);
        RECT l = { b.left + S(18), b.top, right, b.bottom };
        if (r->desc[0]) { l.top += S(13); l.bottom = l.top + S(20); }
        SelectObject(dc, g_fNorm); SetTextColor(dc, fg);
        DrawTextW(dc, r->label, -1, &l, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
        if (r->desc[0]) {
            RECT d = { l.left, l.bottom + S(2), right, b.bottom };
            SelectObject(dc, g_fSmall); SetTextColor(dc, C_GRAY);
            DrawTextW(dc, r->desc, -1, &d, DT_LEFT | DT_WORDBREAK | DT_NOPREFIX);
        }
        int cy = (b.top + b.bottom) / 2;
        if (r->kind == K_TOGGLE) {
            RECT k = { b.right - S(58), cy - S(10), b.right - S(18), cy + S(10) };
            DrawSwitch(dc, &k, r->on, r->off);
        } else {
            RECT v = { b.right - S(14) - ButtonWidth(dc, r), cy - S(16), b.right - S(14), cy + S(16) };
            FillRound(dc, &v, r->off ? C_DIS : hot ? C_HOVER : C_PANEL2, S(6));
            SelectObject(dc, g_fNorm); SetTextColor(dc, fg);
            RECT vt = v;
            if (r->kind == K_CHOICE) { vt.left += S(14); vt.right -= S(28); RECT g = { v.right - S(30), v.top, v.right - S(8), v.bottom }; DrawGlyph(dc, &g, 0xE70D, C_GRAY, g_fIcon); SelectObject(dc, g_fNorm); SetTextColor(dc, fg); }
            DrawTextW(dc, r->value, -1, &vt, (r->kind == K_CHOICE ? DT_LEFT : DT_CENTER) | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
        }
    }
    RECT nav = { 0, 0, NAV_W, cr.bottom }; FillRect(dc, &nav, g_brPanel);
    RECT sep = { NAV_W, 0, NAV_W + 1, cr.bottom }; FillRectC(dc, &sep, C_SEP);
    RECT nt = { S(22), S(18), NAV_W - S(10), S(52) };
    SelectObject(dc, g_fBig); SetTextColor(dc, C_WHITE);
    DrawTextW(dc, TR(L"Ayarlar"), -1, &nt, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
    for (int i = 0; i < NSEC; i++) {
        RECT r = { S(10), S(64) + i * S(38), NAV_W - S(10), S(98) + i * S(38) };
        if (i == section) { FillRound(dc, &r, C_SELBG, S(6)); RECT b = { r.left, r.top + S(8), r.left + S(3), r.bottom - S(8) }; FillRectC(dc, &b, C_GREEN); }
        else if (i == navHover) FillRound(dc, &r, C_PANEL2, S(6));
        r.left += S(14);
        SelectObject(dc, i == section ? g_fSemi : g_fNorm); SetTextColor(dc, i == section ? C_WHITE : C_GRAY);
        DrawTextW(dc, TR(SECTIONS[i]), -1, &r, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
    }
    BitBlt(dc0, 0, 0, cr.right, cr.bottom, dc, 0, 0, SRCCOPY);
    SelectObject(dc, old); DeleteObject(bm); DeleteDC(dc);
    EndPaint(h, &ps);
}
static int Pick(int i, const wchar_t *const *names, int n, int cur) {   // seçenek menüsü; vazgeçilirse -1
    RECT cr; GetClientRect(W, &cr); RECT c; Content(cr.right, &c);
    POINT p = { c.right - S(14), rows[i].y - scroll + rows[i].h / 2 + S(18) }; ClientToScreen(W, &p);
    HMENU m = CreatePopupMenu();
    for (int k = 0; k < n; k++) AppendMenuW(m, MF_STRING | (k == cur ? MF_CHECKED : 0), k + 1, names[k]);
    int r = TrackPopupMenu(m, TPM_RETURNCMD | TPM_RIGHTALIGN, p.x, p.y, 0, g_hwnd, NULL);
    DestroyMenu(m);
    return r - 1;
}
static void Act(int i) {
    if (i < 0 || i >= nrows || rows[i].off || rows[i].kind == K_HEAD) return;
    const wchar_t *n[32];
    int c;
    switch (rows[i].act) {
    case A_LANG: {
        int count = LangCount() < 32 ? LangCount() : 32;
        for (int k = 0; k < count; k++) n[k] = LangNative(k);
        c = Pick(i, n, count, LangCur()); if (c >= 0) LangChoose(c);
        break;
    }
    case A_THEME:
        for (int k = 0; k < 3; k++) n[k] = ThemeName(k);
        c = Pick(i, n, 3, ThemeNow()); if (c >= 0) AppearanceChoose(2000 + c);
        break;
    case A_BAR0: AppearanceChoose(2012); break;
    case A_BAR0 + 1: AppearanceChoose(2010); break;
    case A_BAR0 + 2: AppearanceChoose(2013); break;
    case A_BAR0 + 3: AppearanceChoose(2014); break;
    case A_PAR:
        n[0] = TR(L"1 (sırayla)"); n[1] = L"2"; n[2] = L"3"; n[3] = L"4";
        c = Pick(i, n, 4, DlOption(DO_PARALLEL) - 1); if (c >= 0) DlOptionSet(DO_PARALLEL, c + 1);
        break;
    case A_COMPAT:
        n[0] = SysCodec(1) ? TR(L"Otomatik (bu bilgisayar AV1 açabiliyor: en küçük dosya)") : TR(L"Otomatik (bu bilgisayar AV1 açamıyor: her yerde açılan H.264)");
        n[1] = TR(L"Her bilgisayarda açılsın (H.264 + AAC, başkalarına göndereceksen)");
        n[2] = TR(L"Her zaman en küçük (AV1; bazı bilgisayarlarda eklenti ister)");
        c = Pick(i, n, 3, DlOption(DO_COMPAT)); if (c >= 0) DlOptionSet(DO_COMPAT, c);
        break;
    case A_AV1: ShellExecuteW(g_hwnd, L"open", L"ms-windows-store://pdp/?ProductId=9MVZQVXJBQ9V", NULL, NULL, SW_SHOWNORMAL); break;
    case A_SHRINK: DlOptionSet(DO_SHRINK, !DlOption(DO_SHRINK)); break;
    case A_SPONSOR: DlOptionSet(DO_SPONSOR, !DlOption(DO_SPONSOR)); break;
    case A_SESSION: DlOptionSet(DO_SESSION, !DlOption(DO_SESSION)); break;
    case A_LOGIN: DlSiteLogin(); break;
    case A_COOKIES: DlLoadCookies(); break;
    case A_FORGET: DlForgetLogins(); break;
    case A_RFMT:
        n[0] = TR(L"Otomatik"); n[1] = L"H.264";
        c = Pick(i, n, 2, RecOption(RO_H264)); if (c >= 0) RecOptionSet(RO_H264, c);
        break;
    case A_RSHRINK: RecOptionSet(RO_SHRINK, !RecOption(RO_SHRINK)); break;
    case A_RBUF: RecOptionSet(RO_REPLAY, !RecOption(RO_REPLAY)); break;
    case A_RASK: RecOptionSet(RO_ASK, !RecOption(RO_ASK)); break;
    case A_RMIN: RecOptionSet(RO_MINIMIZE, !RecOption(RO_MINIMIZE)); break;
    case A_UPDATE: UpdCheck(TRUE); break;
    case A_AUTOUPD: SaveSettingInt(L"OtoGuncelle", !GetSettingInt(L"OtoGuncelle", 1)); UpdSchedule(); break;
    case A_YTDLP: SendMessageW(g_hwnd, WM_YT_REQUEST, 0, 0); break;
    case A_REPORT:
        n[0] = TR(L"Göndermeden önce sor"); n[1] = TR(L"Sormadan gönder"); n[2] = TR(L"Gönderme");
        c = Pick(i, n, 3, GetSettingInt(L"HataRaporu", 0)); if (c >= 0) SaveSettingInt(L"HataRaporu", c);
        break;
    case A_REPORTDIR: HataKlasorAc(); break;
    }
    Refresh();
}
static int RowAt(int x, int y) {
    RECT cr; GetClientRect(W, &cr); RECT c; Content(cr.right, &c);
    if (x < c.left || x >= c.right) return -1;
    for (int i = 0; i < nrows; i++) if (rows[i].kind != K_HEAD && y + scroll >= rows[i].y && y + scroll < rows[i].y + rows[i].h) return i;
    return -1;
}
static int NavAt(int x, int y) { int i = (y - S(64)) / S(38); return x < NAV_W && y >= S(64) && i < NSEC ? i : -1; }
void SettingsOpen(int s) {
    if (s < 0 || s >= NSEC) return;
    section = s; scroll = 0; hover = focus = -1;
    Refresh();
}
static void MoveFocus(int d) {
    int i = focus;
    do i += d; while (i >= 0 && i < nrows && rows[i].kind == K_HEAD);
    if (i < 0 || i >= nrows) return;
    focus = i;
    RECT cr; GetClientRect(W, &cr);
    if (rows[i].y < scroll + S(12)) scroll = rows[i].y - S(12);
    if (rows[i].y + rows[i].h > scroll + cr.bottom - S(12)) scroll = rows[i].y + rows[i].h - cr.bottom + S(12);
    Refresh();
}
static LRESULT CALLBACK Proc(HWND h, UINT m, WPARAM w, LPARAM l) {
    switch (m) {
    case WM_ERASEBKGND: return 1;
    case WM_PAINT: Paint(h); return 0;
    case WM_SIZE: if (W && IsWindowVisible(h)) Refresh(); return 0;
    case WM_SETFOCUS: case WM_KILLFOCUS: InvalidateRect(h, NULL, FALSE); return 0;
    case WM_GETDLGCODE: return DLGC_WANTARROWS | DLGC_WANTCHARS;
    case WM_MOUSEWHEEL: scroll -= GET_WHEEL_DELTA_WPARAM(w) * S(90) / WHEEL_DELTA; Refresh(); return 0;
    case WM_VSCROLL: {
        SCROLLINFO si = { sizeof(si), SIF_ALL }; GetScrollInfo(h, SB_VERT, &si);
        switch (LOWORD(w)) {
        case SB_LINEUP: scroll -= S(40); break; case SB_LINEDOWN: scroll += S(40); break;
        case SB_PAGEUP: scroll -= si.nPage; break; case SB_PAGEDOWN: scroll += si.nPage; break;
        case SB_THUMBTRACK: case SB_THUMBPOSITION: scroll = si.nTrackPos; break;
        }
        Refresh(); return 0;
    }
    case WM_KEYDOWN:
        if (w == VK_DOWN) MoveFocus(1);
        else if (w == VK_UP) MoveFocus(-1);
        else if (w == VK_NEXT) SettingsOpen(section + 1);
        else if (w == VK_PRIOR) SettingsOpen(section - 1);
        else if ((w == VK_SPACE || w == VK_RETURN) && !(l & 0x40000000)) Act(focus);
        return 0;
    case WM_MOUSEMOVE: {
        int x = GET_X_LPARAM(l), y = GET_Y_LPARAM(l), r = RowAt(x, y), n = NavAt(x, y);
        if (r != hover || n != navHover) {
            hover = r; navHover = n; InvalidateRect(h, NULL, FALSE);
            TRACKMOUSEEVENT t = { sizeof(t), TME_LEAVE, h, 0 }; TrackMouseEvent(&t);
        }
        return 0;
    }
    case WM_MOUSELEAVE: hover = navHover = -1; InvalidateRect(h, NULL, FALSE); return 0;
    case WM_SETCURSOR:
        if (LOWORD(l) == HTCLIENT && (navHover >= 0 || (hover >= 0 && hover < nrows && !rows[hover].off))) { SetCursor(LoadCursor(NULL, IDC_HAND)); return TRUE; }
        break;
    case WM_LBUTTONDOWN: {
        int x = GET_X_LPARAM(l), y = GET_Y_LPARAM(l), n = NavAt(x, y);
        SetFocus(h); focus = -1;
        if (n >= 0) SettingsOpen(n); else Act(RowAt(x, y));
        return 0;
    }
    }
    return DefWindowProcW(h, m, w, l);
}
void SettingsCreate(HWND parent) {
    WNDCLASSW wc = { 0 }; wc.lpfnWndProc = Proc; wc.hInstance = GetModuleHandleW(NULL);
    wc.lpszClassName = L"VDSettings"; wc.hCursor = LoadCursor(NULL, IDC_ARROW);
    RegisterClassW(&wc);
    W = CreateWindowW(L"VDSettings", L"", WS_CHILD | WS_VSCROLL, 0, 0, 10, 10, parent, NULL, NULL, NULL);
    DarkScroll(W);
}
void SettingsLayout(int w, int h) { if (W) MoveWindow(W, 0, S(60), w, h - S(60) - S(32), TRUE); }
void SettingsShow(BOOL show) { if (!W) return; if (show) Refresh(); ShowWindow(W, show ? SW_SHOW : SW_HIDE); if (show) SetFocus(W); }
void SettingsRefresh(void) { if (W && IsWindowVisible(W)) Refresh(); }
