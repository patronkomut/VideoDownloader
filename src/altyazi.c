// VideoDownloader editörü - otomatik altyazı (editor.c içine eklenir)
// Konuşma tanıma: whisper.cpp (MIT, https://github.com/ggerganov/whisper.cpp). Shotcut motoruyla birlikte gelen whisper-cli.exe kullanılır,
// dil modeli ilk kullanımda Hugging Face'teki resmi whisper.cpp deposundan indirilir (%LOCALAPPDATA%\VideoDownloader\whisper).
// Akış: zaman çizelgesinin sesi MLT ile 16 kHz WAV'a dökülür -> whisper SRT üretir -> her cümle yeni bir yazı izine yazı klibi olur.
#include <wininet.h>

#define MAXSEG MAXT
static volatile LONG S_busy = 0, S_stop = 0;
static HANDLE S_proc = NULL;
static wchar_t S_mlt[MAX_PATH], S_err[600];
static int S_big = 1;
// konuşma dili (whisper -l). İlk 6'nın sırası eski ayarlarla uyum için sabit.
#define S_NLANG 15
static const wchar_t *S_LANG[S_NLANG] = { L"tr", L"auto", L"en", L"de", L"ar", L"ru", L"fr", L"es", L"pt", L"it", L"nl", L"zh", L"ja", L"ko", L"hi" };
static const wchar_t *SubLangName(int i) {
    if (i == 1) return TR(L"Otomatik algıla");
    for (int k = 0; k < LangCount(); k++) if (!lstrcmpW(LangCode(k), S_LANG[i])) return LangNative(k);
    return S_LANG[i];
}
static int SubLang(void) {
    int def = 0; for (int i = 0; i < S_NLANG; i++) if (!lstrcmpW(S_LANG[i], LangCode(LangCur()))) def = i;   // varsayılan: arayüz dili
    int v = GetSettingInt(L"AltyaziDil", def); return v < 0 || v >= S_NLANG ? def : v;
}
typedef struct { double a, b; wchar_t t[256]; } SubSeg;
static SubSeg *S_seg = NULL; static int S_n = 0;
static const struct { const wchar_t *file; const wchar_t *url; int mb; } S_MODEL[2] = {
    { L"ggml-small-q5_1.bin", L"https://huggingface.co/ggerganov/whisper.cpp/resolve/main/ggml-small-q5_1.bin", 182 },
    { L"ggml-large-v3-turbo-q5_0.bin", L"https://huggingface.co/ggerganov/whisper.cpp/resolve/main/ggml-large-v3-turbo-q5_0.bin", 547 },
};
static void SubDir(wchar_t *out) {
    wchar_t *la = NULL; out[0] = 0;
    if (SUCCEEDED(SHGetKnownFolderPath(&FOLDERID_LocalAppData, 0, NULL, &la))) { PathJoin(out, la, L"VideoDownloader\\whisper"); CoTaskMemFree(la); }
}
static BOOL SubModel(int big, wchar_t *path) { wchar_t d[MAX_PATH]; SubDir(d); PathJoin(path, d, S_MODEL[big].file); return FileExists(path); }

// satır satır okuyan gizli çalıştırıcı; cb satırı inceler, 1 döndürürse işlem durdurulur
typedef int (*LineFn)(const char *line);
static int SubRun(const wchar_t *cmd, const wchar_t *cwd, LineFn cb) {
    SECURITY_ATTRIBUTES sa = { sizeof(sa), NULL, TRUE };
    HANDLE rd, wr; CreatePipe(&rd, &wr, &sa, 0); SetHandleInformation(rd, HANDLE_FLAG_INHERIT, 0);
    STARTUPINFOW si = { sizeof(si) }; si.dwFlags = STARTF_USESTDHANDLES; si.hStdOutput = wr; si.hStdError = wr;
    PROCESS_INFORMATION pi;
    HANDLE job = CreateJobObjectW(NULL, NULL);
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION li; memset(&li, 0, sizeof(li));
    li.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    SetInformationJobObject(job, JobObjectExtendedLimitInformation, &li, sizeof(li));
    static wchar_t cl[MAX_PATH * 6]; lstrcpynW(cl, cmd, MAX_PATH * 6);
    BOOL ok = CreateProcessW(NULL, cl, NULL, NULL, TRUE, CREATE_NO_WINDOW | BELOW_NORMAL_PRIORITY_CLASS | CREATE_SUSPENDED, NULL, cwd, &si, &pi);
    CloseHandle(wr);
    if (!ok) { CloseHandle(rd); CloseHandle(job); return -1; }
    AssignProcessToJobObject(job, pi.hProcess);
    ResumeThread(pi.hThread); CloseHandle(pi.hThread);
    S_proc = pi.hProcess;
    char buf[4096], line[1024]; int ln = 0; DWORD got; BOOL killed = FALSE;
    while (ReadFile(rd, buf, sizeof(buf), &got, NULL) && got) {
        for (DWORD k = 0; k < got; k++) {
            if (buf[k] == '\n' || buf[k] == '\r') { line[ln] = 0; if (ln && cb && !killed && cb(line)) { killed = TRUE; TerminateJobObject(job, 3); } ln = 0; }
            else if (ln < 1020) line[ln++] = buf[k];
        }
    }
    CloseHandle(rd);
    WaitForSingleObject(pi.hProcess, INFINITE);
    DWORD code = 1; GetExitCodeProcess(pi.hProcess, &code);
    S_proc = NULL; CloseHandle(pi.hProcess); CloseHandle(job);
    if (S_stop) return -2;
    return killed ? -3 : (int)code;
}
static BOOL SubDownload(int big, const wchar_t *dst) {
    wchar_t part[MAX_PATH]; wsprintfW(part, L"%s.indiriliyor", dst);
    HINTERNET net = InternetOpenW(L"VideoDownloader", INTERNET_OPEN_TYPE_PRECONFIG, NULL, NULL, 0);
    if (!net) { lstrcpyW(S_err, TR(L"İnternete bağlanılamadı.")); return FALSE; }
    { DWORD to = 60000; InternetSetOptionW(net, INTERNET_OPTION_RECEIVE_TIMEOUT, &to, sizeof(to)); InternetSetOptionW(net, INTERNET_OPTION_CONNECT_TIMEOUT, &to, sizeof(to)); }
    HANDLE f = CreateFileW(part, GENERIC_WRITE, 0, NULL, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (f == INVALID_HANDLE_VALUE) { InternetCloseHandle(net); lstrcpyW(S_err, TR(L"Dosya yazılamadı.")); return FALSE; }
    LARGE_INTEGER fsz; GetFileSizeEx(f, &fsz);
    long long tot = fsz.QuadPart, size = 0; SetFilePointer(f, 0, NULL, FILE_END);
    static BYTE buf[1 << 16]; DWORD got; int lastPct = -1; BOOL ok = FALSE;
    for (int attempt = 0; attempt < 40 && !ok && !S_stop; attempt++) {
        wchar_t hdr[80] = L""; if (tot > 0) swprintf(hdr, 80, L"Range: bytes=%lld-\r\n", tot);
        HINTERNET u = InternetOpenUrlW(net, S_MODEL[big].url, hdr[0] ? hdr : NULL, hdr[0] ? (DWORD)-1 : 0, INTERNET_FLAG_RELOAD | INTERNET_FLAG_NO_CACHE_WRITE | INTERNET_FLAG_SECURE, 0);
        if (!u) { Sleep(3000); continue; }
        DWORD st = 0, sl = sizeof(st); HttpQueryInfoW(u, HTTP_QUERY_STATUS_CODE | HTTP_QUERY_FLAG_NUMBER, &st, &sl, NULL);
        long long cl = 0; { wchar_t c[32]; DWORD cs = sizeof(c); if (HttpQueryInfoW(u, HTTP_QUERY_CONTENT_LENGTH, c, &cs, NULL)) cl = _wtoi64(c); }
        if (st == 416 && tot > ((long long)S_MODEL[big].mb << 20) * 9 / 10) { InternetCloseHandle(u); ok = TRUE; break; }
        if (st == 200) { if (tot > 0) { SetFilePointer(f, 0, NULL, FILE_BEGIN); SetEndOfFile(f); tot = 0; } if (cl > 0) size = cl; }
        else if (st == 206) { if (cl > 0) size = tot + cl; }
        else { InternetCloseHandle(u); Sleep(3000); continue; }
        BOOL broke = FALSE;
        for (;;) {
            if (S_stop) { broke = TRUE; break; }
            if (!InternetReadFile(u, buf, sizeof(buf), &got)) { broke = TRUE; break; }
            if (!got) break;
            DWORD w2; if (!WriteFile(f, buf, got, &w2, NULL) || w2 != got) { broke = TRUE; attempt = 99; break; }
            tot += got;
            int pct = size > 0 ? (int)(tot * 100 / size) : 0;
            if (pct != lastPct) { lastPct = pct; PostMessageW(g_hwnd, WM_APP_SUB, 1, pct); }
        }
        InternetCloseHandle(u);
        if (!broke && (size <= 0 || tot >= size)) ok = TRUE; else if (!S_stop) Sleep(2000);
    }
    CloseHandle(f); InternetCloseHandle(net);
    if (!ok || tot < ((long long)S_MODEL[big].mb << 20) * 9 / 10) { if (!S_stop) lstrcpyW(S_err, TR(L"Konuşma tanıma modeli indirilemedi. Tekrar denediğinde kaldığı yerden devam eder.")); return FALSE; }
    return MoveFileExW(part, dst, MOVEFILE_REPLACE_EXISTING);
}
// whisper çıktısı: ilerleme ve ekran kartı listesi
static int S_gpuUsed = 0, S_gpuWant = -1, S_lastPct = -1;
static int WhisperLine(const char *l) {
    const char *p = strstr(l, "progress =");
    if (p) { int v = atoi(p + 10); if (v != S_lastPct) { S_lastPct = v; PostMessageW(g_hwnd, WM_APP_SUB, 3, v); } return 0; }
    // "ggml_vulkan: 1 = NVIDIA GeForce RTX 4050 Laptop GPU (NVIDIA) | ..." : NVIDIA kartı seç
    p = strstr(l, "ggml_vulkan: ");
    if (p && p[13] >= '0' && p[13] <= '9' && p[14] == ' ' && p[15] == '=') {
        int idx = p[13] - '0';
        if ((strstr(p, "NVIDIA") || strstr(p, "Radeon RX")) && S_gpuWant < 0) { S_gpuWant = idx; if (idx != S_gpuUsed) return 1; }
    }
    return 0;
}
static void SubParseSrt(const wchar_t *file) {
    S_n = 0;
    HANDLE f = CreateFileW(file, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL); if (f == INVALID_HANDLE_VALUE) return;
    DWORD sz = GetFileSize(f, NULL); if (sz > 8 << 20) { CloseHandle(f); return; }
    char *b = (char *)malloc(sz + 1); DWORD rd = 0; ReadFile(f, b, sz, &rd, NULL); b[rd] = 0; CloseHandle(f);
    char *p = b;
    while (*p && S_n < MAXSEG) {
        int h1, m1, s1, x1, h2, m2, s2, x2;
        char *arrow = strstr(p, "-->"); if (!arrow) break;
        char *ls = arrow; while (ls > b && ls[-1] != '\n') ls--;
        if (sscanf(ls, "%d:%d:%d,%d --> %d:%d:%d,%d", &h1, &m1, &s1, &x1, &h2, &m2, &s2, &x2) != 8) { p = arrow + 3; continue; }
        char *t = strchr(arrow, '\n'); if (!t) break; t++;
        char txt[1024]; int k = 0;
        while (*t && !(*t == '\n' || (*t == '\r' && t[1] == '\n')) ) {   // boş satıra kadar
            char *e = strchr(t, '\n'); if (!e) e = t + strlen(t);
            int L = (int)(e - t); if (L && t[L - 1] == '\r') L--;
            if (k && k < 1000) txt[k++] = ' ';
            for (int q = 0; q < L && k < 1000; q++) txt[k++] = t[q];
            t = *e ? e + 1 : e;
        }
        txt[k] = 0;
        char *s = txt; while (*s == ' ') s++;
        if (*s && strcmp(s, "[BLANK_AUDIO]") && strcmp(s, "[Music]") && strcmp(s, "[Müzik]")) {
            SubSeg *g = &S_seg[S_n];
            g->a = h1 * 3600 + m1 * 60 + s1 + x1 / 1000.0; g->b = h2 * 3600 + m2 * 60 + s2 + x2 / 1000.0;
            wchar_t *w = FromUtf8(s); lstrcpynW(g->t, w ? w : L"", 256); free(w);
            if (g->b - g->a >= 0.2) S_n++;
        }
        p = t;
    }
    free(b);
}
static DWORD WINAPI SubThread(LPVOID a) {
    (void)a;
    S_err[0] = 0; S_n = 0;
    wchar_t model[MAX_PATH], dir[MAX_PATH]; SubDir(dir); SHCreateDirectoryExW(NULL, dir, NULL);
    if (!SubModel(S_big, model) && !SubDownload(S_big, model)) goto done;
    if (S_stop) goto done;
    PostMessageW(g_hwnd, WM_APP_SUB, 2, 0);
    wchar_t tmp[MAX_PATH], wav[MAX_PATH], base[MAX_PATH], srt[MAX_PATH]; GetTempPathW(MAX_PATH, tmp);
    PathJoin(wav, tmp, L"VideoDownloader_altyazi.wav"); PathJoin(base, tmp, L"VideoDownloader_altyazi"); wsprintfW(srt, L"%s.srt", base);
    DeleteFileW(srt);
    const wchar_t *root = EngRoot();
    static wchar_t cmd[MAX_PATH * 6];
    // 1) zaman çizelgesinin sesi (müzik dahil; whisper konuşmayı ayırır)
    wsprintfW(cmd, L"\"%s\\melt.exe\" \"%s\" -consumer avformat:\"%s\" ar=16000 channels=1 acodec=pcm_s16le vn=1 real_time=-2", root, S_mlt, wav);
    int r = SubRun(cmd, root, NULL);
    if (r == -2) goto done;
    if (!FileExists(wav)) { lstrcpyW(S_err, TR(L"Videonun sesi alınamadı.")); goto done; }
    // 2) konuşmayı yazıya dök (dili kendisi bulur). İlk denemede Vulkan listesinden NVIDIA kart seçilir.
    for (int pass = 0; pass < 2; pass++) {
        int g = GetSettingInt(L"AltyaziGpu", -1); S_gpuUsed = g < 0 ? 0 : g; S_gpuWant = g >= 0 ? g : -1; S_lastPct = -1;
        wsprintfW(cmd, L"\"%s\\whisper-cli.exe\" -m \"%s\" -f \"%s\" -l %s -osrt -of \"%s\" -ml 48 -sow -pp -dev %d", root, model, wav, S_LANG[SubLang()], base, S_gpuUsed);
        r = SubRun(cmd, root, WhisperLine);
        if (S_gpuWant >= 0) SaveSettingInt(L"AltyaziGpu", S_gpuWant);
        if (r == -3 && pass == 0) continue;   // NVIDIA kart bulundu: onunla yeniden başla
        break;
    }
    if (r == -2) goto done;
    if (!FileExists(srt)) { wsprintfW(S_err, TR(L"Konuşma yazıya dökülemedi (kod %d)."), r); goto done; }
    SubParseSrt(srt);
    if (!S_n) lstrcpyW(S_err, TR(L"Videoda anlaşılır bir konuşma bulunamadı."));
done:
    PostMessageW(g_hwnd, WM_APP_SUB, 0, 0);
    return 0;
}
void EdSubOnMsg(WPARAM w, LPARAM l) {
    wchar_t t[512];
    if (w == 1) { wsprintfW(t, TR(L"Konuşma tanıma modeli indiriliyor (yalnızca ilk seferde)... %%%d"), (int)l); SetStatusText(t); return; }
    if (w == 2) { SetStatusText(TR(L"Otomatik altyazı: ses hazırlanıyor...")); return; }
    if (w == 3) { wsprintfW(t, TR(L"Otomatik altyazı: konuşma yazıya dökülüyor... %%%d"), (int)l); SetStatusText(t); return; }
    InterlockedExchange(&S_busy, 0);
    if (S_stop) { InterlockedExchange(&S_stop, 0); SetStatusText(TR(L"Otomatik altyazı durduruldu.")); return; }
    if (S_err[0]) { SetStatusText(TR(L"Otomatik altyazı yapılamadı.")); Msg(NULL, S_err, MB_ICONWARNING); return; }
    PushUndo();
    int trk = T.nt ? TrkRows(3) : 0; if (trk >= MAXTRK) trk = MAXTRK - 1;
    int added = 0;
    for (int i = 0; i < S_n && T.nt < MAXT; i++) {
        TClip c; memset(&c, 0, sizeof(c));
        lstrcpynW(c.text, S_seg[i].t, 256);
        c.start = S_seg[i].a; c.dur = S_seg[i].b - S_seg[i].a;
        c.size = 6; c.color = 0; c.pos = 7; c.box = 1; c.font = 0; c.anim = 0; c.trk = trk;
        T.t[T.nt++] = c; added++;
    }
    selType = 0; selIdx = -1;
    Changed(); UpdateProps(); Relayout(); SeekTo(playhead);
    wsprintfW(t, TR(L"Otomatik altyazı eklendi: %d satır, ayrı bir yazı izinde. Yanlış kelimeleri yazıya tıklayıp düzeltebilirsin."), added);
    SetStatusText(t);
#ifdef VD_TEST
    { char b[120]; snprintf(b, sizeof b, "SUB done n=%d added=%d gpu=%d", S_n, added, GetSettingInt(L"AltyaziGpu", -1)); TestLog(b); }
#endif
}
static void EdAutoSubs(int big) {
    if (S_busy) { InterlockedExchange(&S_stop, 1); HANDLE p = S_proc; if (p) TerminateProcess(p, 1); return; }
    if (!T.nv && !T.na && !T.no) { Msg(NULL, TR(L"Önce zaman çizelgesine konuşma içeren bir video ekle."), MB_ICONINFORMATION); return; }
    if (!E_eng || !EngRoot()[0]) { Msg(NULL, TR(L"Otomatik altyazı profesyonel video motoruyla çalışır. Proje menüsünden \"Profesyonel video motoru\"nu aç."), MB_ICONINFORMATION); return; }
    wchar_t model[MAX_PATH];
    if (!SubModel(big, model)) {
        wchar_t q[600];
        wsprintfW(q, TR(L"Otomatik altyazı, konuşmayı bu bilgisayarda (internete göndermeden) yazıya döker. Türkçe dahil 90'dan fazla dili tanır.\n\n"
                     L"Bunun için konuşma tanıma modeli bir kez indirilir (yaklaşık %d MB).%s\n\nŞimdi indirilsin mi?"),
                  S_MODEL[big].mb, big ? TR(L"\nBu en doğru modeldir; yavaş internette uzun sürebilir.") : L"");
        if (Msg(NULL, q, MB_YESNO | MB_ICONQUESTION) != IDYES) return;
    }
    if (!S_seg) S_seg = (SubSeg *)calloc(MAXSEG, sizeof(SubSeg));
    DWORD len = GetTempPathW(MAX_PATH, S_mlt);
    if (!S_seg || !len || len + 28 >= MAX_PATH) { Msg(NULL, TR(L"Geçici dosya yazılamadı."), MB_ICONWARNING); return; }
    wcscat(S_mlt, L"VideoDownloader_altyazi.mlt");
    if (!WriteMltFull(S_mlt)) { Msg(NULL, TR(L"Geçici dosya yazılamadı."), MB_ICONWARNING); return; }
    S_big = big; InterlockedExchange(&S_stop, 0); InterlockedExchange(&S_busy, 1);
    HANDLE h = CreateThread(NULL, 0, SubThread, NULL, 0, NULL);
    if (h) CloseHandle(h); else { InterlockedExchange(&S_busy, 0); SetStatusText(TR(L"Geçici dosya yazılamadı.")); return; }
    SetStatusText(TR(L"Otomatik altyazı başladı..."));
}
#ifdef VD_TEST
void EdTestSubs(int big, int lang) { SaveSettingInt(L"AltyaziDil", lang); if (!S_seg) S_seg = (SubSeg *)calloc(MAXSEG, sizeof(SubSeg)); GetTempPathW(MAX_PATH, S_mlt); wcscat(S_mlt, L"VideoDownloader_altyazi.mlt"); WriteMltFull(S_mlt); S_big = big; S_stop = 0; S_busy = 1; CloseHandle(CreateThread(NULL, 0, SubThread, NULL, 0, NULL)); }
#endif
