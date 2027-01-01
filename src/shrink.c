// VideoDownloader - küçültme kuyruğu (AV1 ile yeniden sıkıştırma)
// İndirilen videolar, ekran kayıtları ve kitaplıktan seçilen dosyalar sırayla, arka planda,
// en düşük öncelikte SVT-AV1 ile yeniden sıkıştırılır. Yeni dosya yeterince küçük değilse orijinal kalır.
// Bekleyen işler <kök>\.vd\kucult.txt dosyasında tutulur; program kapanıp açılınca kaldığı yerden devam eder.
#include "common.h"

#define SQ_MAX 512
typedef struct { wchar_t path[MAX_PATH]; int mode; } SqItem;   // mode: 0 elle (orijinal Geri Dönüşüm Kutusu'na), 1 indirme, 2 kayıt, 3 paylaşım kopyası
static SqItem *Q; static int Qn = 0;
static CRITICAL_SECTION Qcs; static HANDLE Qev;
static volatile LONG Q_busy = 0, Q_exit = 0;
static HANDLE Q_job = NULL;
static volatile LONGLONG Q_saved = 0; static volatile int Q_done = 0, Q_fail = 0, Q_total = 0, Q_idx = 0;
static wchar_t Q_file[MAX_PATH], Q_cur[MAX_PATH], Q_share[MAX_PATH];
static volatile int Q_nshare = 0, Q_curMode = 0;

static void SaveQueue(void) {   // Qcs içinde çağrılır
    if (!Q_file[0]) return;
    if (!Qn && !Q_cur[0]) { DeleteFileW(Q_file); return; }
    wchar_t dir[MAX_PATH], tmp[MAX_PATH];
    lstrcpynW(dir, Q_file, MAX_PATH);
    wchar_t *sep = wcsrchr(dir, L'\\');
    if (!sep) return;
    sep[1] = 0;
    if (!GetTempFileNameW(dir, L"vdq", 0, tmp)) return;
    HANDLE f = CreateFileW(tmp, GENERIC_WRITE, 0, NULL, TRUNCATE_EXISTING, 0, NULL);
    if (f == INVALID_HANDLE_VALUE) { DeleteFileW(tmp); return; }
    BOOL ok = TRUE;
    for (int i = Q_cur[0] ? -1 : 0; ok && i < Qn; i++) {
        char line[MAX_PATH * 3 + 8];
        int n = snprintf(line, 8, "%d\t", i < 0 ? Q_curMode : Q[i].mode);
        if (n <= 0 || n >= 8) { ok = FALSE; break; }
        int bytes = WideCharToMultiByte(CP_UTF8, 0, i < 0 ? Q_cur : Q[i].path, -1,
                                        line + n, MAX_PATH * 3, NULL, NULL);
        if (!bytes) { ok = FALSE; break; }
        line[n+bytes-1] = '\n';
        ok = WriteBytes(f, line, n+bytes);
    }
    CommitFile(f, tmp, Q_file, ok);
}
static BOOL InQueue(const wchar_t *p) {
    for (int i = 0; i < Qn; i++) if (!lstrcmpiW(Q[i].path, p)) return TRUE;
    return Q_busy && !lstrcmpiW(Q_cur, p);
}
void ShrinkAdd(const wchar_t *path, int mode) {
    if (!Q || !path || !path[0]) return;
    // AV1'e çevrilen dosya Windows'un oynatıcısında açılmayacaksa otomatik küçültme yapma
    if ((mode == 1 && DlCompat()) || (mode == 2 && !SysCodec(1))) return;
    EnterCriticalSection(&Qcs);
    if (Qn + !!Q_cur[0] < SQ_MAX && !InQueue(path)) {
        if (mode == 3) { memmove(&Q[1], &Q[0], sizeof(SqItem) * Qn); lstrcpynW(Q[0].path, path, MAX_PATH); Q[0].mode = 3; Qn++; }   // paylaşım: kullanıcı bekliyor, öne al
        else { lstrcpynW(Q[Qn].path, path, MAX_PATH); Q[Qn].mode = mode; Qn++; }
        if (!Q_busy && Qn == 1) { Q_saved = 0; Q_done = Q_fail = 0; Q_total = 0; Q_idx = 0; Q_nshare = 0; Q_share[0] = 0; }
        Q_total++;
        SaveQueue();
    }
    LeaveCriticalSection(&Qcs);
    SetEvent(Qev);
}
void ShrinkMoved(const wchar_t *from, const wchar_t *to) {
    if (!Q) return;
    int L = lstrlenW(from); BOOL changed = FALSE;
    EnterCriticalSection(&Qcs);
    for (int i = 0; i < Qn; i++) {
        wchar_t *p = Q[i].path, rest[MAX_PATH]; int n = lstrlenW(p);
        if (n < L || (n > L && p[L] != L'\\') || CompareStringOrdinal(p, L, from, L, TRUE) != CSTR_EQUAL) continue;
        if (lstrlenW(to) + n - L >= MAX_PATH) continue;
        lstrcpyW(rest, p + L); lstrcpyW(p, to); lstrcatW(p, rest); changed = TRUE;
    }
    if (changed) SaveQueue();
    LeaveCriticalSection(&Qcs);
}
BOOL ShrinkBusy(void) { return Q_busy || Qn > 0; }
void ShrinkStopForExit(void) { StopTask(&Q_job, &Q_exit, TRUE); SetEvent(Qev); }

// ---------- dosya inceleme ----------
typedef struct { char vcodec[24], acodec[24], pixfmt[24]; int w, h, ach; double fps, dur; double vbr, abr, totbr; } SqInfo;
static void ParseKV(char *o, SqInfo *in, BOOL audio) {
    char *line = o;
    while (*line) {
        char *nl = strchr(line, '\n'); if (nl) *nl = 0;
        size_t L = strlen(line); if (L && line[L - 1] == '\r') line[L - 1] = 0;
        if (!strncmp(line, "codec_name=", 11)) lstrcpynA(audio ? in->acodec : in->vcodec, line + 11, 24);
        else if (!strncmp(line, "width=", 6)) in->w = atoi(line + 6);
        else if (!strncmp(line, "pix_fmt=", 8)) lstrcpynA(in->pixfmt, line + 8, 24);
        else if (!strncmp(line, "height=", 7)) in->h = atoi(line + 7);
        else if (!strncmp(line, "channels=", 9)) in->ach = atoi(line + 9);
        else if (!strncmp(line, "avg_frame_rate=", 15)) { int a = 0, b = 1; sscanf(line + 15, "%d/%d", &a, &b); if (b > 0) in->fps = (double)a / b; }
        else if (!strncmp(line, "duration=", 9)) { double d = atof(line + 9); if (d > in->dur) in->dur = d; }
        else if (!strncmp(line, "bit_rate=", 9)) { double b = atof(line + 9); if (audio) { if (!in->abr) in->abr = b; } else if (!in->vbr) in->vbr = b; else in->totbr = b; }
        else if (!audio && !strncmp(line, "rotation=", 9) && RotatedQuarter(line)) { int t = in->w; in->w = in->h; in->h = t; }
        if (!nl) break;
        line = nl + 1;
    }
}
static BOOL Inspect(const wchar_t *p, SqInfo *in) {
    wchar_t cmd[MAX_PATH * 3];
    memset(in, 0, sizeof(*in));
    // video: ek resim (kapak) olmayan ilk görüntü akışı
    wsprintfW(cmd, L"\"%s\\ffprobe.exe\" -v error -select_streams V:0 -show_entries stream=codec_name,width,height,pix_fmt,avg_frame_rate,bit_rate:stream_side_data=rotation:format=duration,bit_rate -of default=nw=1 \"%s\"", g_tools, p);
    char *o = RunCapture(cmd, g_tools, 30000); if (!o) return FALSE;
    // stream bölümü önce gelir: ilk bit_rate akışın, ikincisi dosyanın
    ParseKV(o, in, FALSE); free(o);
    if (in->totbr == 0 && in->vbr > 0) { in->totbr = in->vbr; in->vbr = 0; }   // akışta bit_rate yoksa (mkv/webm) tek değer dosyanındır
    wsprintfW(cmd, L"\"%s\\ffprobe.exe\" -v error -select_streams a:0 -show_entries stream=codec_name,bit_rate,channels -of default=nw=1 \"%s\"", g_tools, p);
    o = RunCapture(cmd, g_tools, 30000);
    if (o) { ParseKV(o, in, TRUE); free(o); }
    if (in->vbr <= 0 && in->totbr > 0) in->vbr = in->totbr - (in->abr > 0 ? in->abr : (in->acodec[0] ? 128000 : 0));
    if (in->vbr <= 0 && in->dur > 0) {   // son çare: dosya boyutundan tahmin
        WIN32_FILE_ATTRIBUTE_DATA fa;
        if (GetFileAttributesExW(p, GetFileExInfoStandard, &fa)) in->vbr = (((ULONGLONG)fa.nFileSizeHigh << 32) | fa.nFileSizeLow) * 8.0 / in->dur * 0.92;
    }
    if (in->fps <= 0 || in->fps > 240) in->fps = 30;
    return in->w > 0 && in->h > 0;
}
// Bu dosyayı yeniden sıkıştırmak anlamlı mı? (görüntü noktası ve kare başına bit = bpp)
static BOOL Worth(const SqInfo *in, int mode) {
    double bpp = in->vbr / ((double)in->w * in->h * in->fps);
    if (!_stricmp(in->vcodec, "av1")) return mode == 0 && bpp > 0.07;      // zaten AV1: yalnızca çok yüksek bit hızında
    BOOL modern = !_stricmp(in->vcodec, "hevc") || !_stricmp(in->vcodec, "vp9");
    double min = modern ? 0.045 : 0.025;   // bunun altı zaten verimli; AV1 belirgin kazanç sağlamaz
    if (mode == 0) min *= 0.7;
    return bpp > min;
}
static ULONGLONG FSize(const wchar_t *p) {
    WIN32_FILE_ATTRIBUTE_DATA fa; if (!GetFileAttributesExW(p, GetFileExInfoStandard, &fa)) return 0;
    return ((ULONGLONG)fa.nFileSizeHigh << 32) | fa.nFileSizeLow;
}
static BOOL ToRecycle(const wchar_t *p) {
    wchar_t from[MAX_PATH + 2]; memset(from, 0, sizeof(from)); lstrcpynW(from, p, MAX_PATH);
    SHFILEOPSTRUCTW op; memset(&op, 0, sizeof(op));
    op.wFunc = FO_DELETE; op.pFrom = from; op.fFlags = FOF_ALLOWUNDO | FOF_NOCONFIRMATION | FOF_SILENT | FOF_NOERRORUI;
    return SHFileOperationW(&op) == 0 && !FileExists(p);
}
static BOOL Playing(const wchar_t *p) {   // ayrı oynatıcı süreci bu dosyayı açmış mı
    wchar_t t[MAX_PATH], act[MAX_PATH]; GetTempPathW(MAX_PATH, t); PathJoin(act, t, L"vd_oynatici_aktif.txt");
    HANDLE f = CreateFileW(act, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    if (f == INVALID_HANDLE_VALUE) return FALSE;
    char buf[65536]; DWORD rd = 0; ReadFile(f, buf, sizeof(buf) - 1, &rd, NULL); buf[rd] = 0; CloseHandle(f);
    char u[MAX_PATH * 3]; WideCharToMultiByte(CP_UTF8, 0, p, -1, u, sizeof(u), NULL, NULL);
    return strstr(buf, u) != NULL;
}

// ---------- kodlama ----------
// dönüş: 0 bitti, 1 hata, 2 kayıt başladığı için yarıda kesildi (sonra tekrar denenecek)
static int RunFf(const wchar_t *cmd, const SqInfo *in, int idx, DWORD prio);
static int Encode(const wchar_t *src, const wchar_t *tmp, const SqInfo *in, BOOL mkv, BOOL subs, int idx) {
    int sh = in->w < in->h ? in->w : in->h;
    int crf = sh <= 480 ? 27 : sh <= 720 ? 28 : sh <= 1080 ? 29 : 31;   // 5.9.7: eskisi (30-34) hızlı sahnelerde bulanıklık yapıyordu
    int preset = sh > 1440 ? 9 : 8;
    // ses: zaten verimliyse dokunma, değilse Opus 96 kbit/sn (stereo)
    wchar_t ac[80];
    BOOL keepA = !_stricmp(in->acodec, "opus") || ((!_stricmp(in->acodec, "aac") || !_stricmp(in->acodec, "mp3")) && in->abr > 0 && in->abr <= 170000);
    if (!in->acodec[0] || keepA) lstrcpyW(ac, L"-c:a copy");
    else lstrcpyW(ac, L"-c:a libopus -b:a 96k -ac 2");
    wchar_t sc[64] = L"-sn";
    if (subs) lstrcpyW(sc, mkv ? L"-map 0:s? -c:s copy" : L"-map 0:s? -c:s mov_text");
    static wchar_t cmd[MAX_PATH * 4];
    wsprintfW(cmd, L"\"%s\\ffmpeg.exe\" -hide_banner -v error -y -i \"%s\" -map 0:V:0 -map 0:a? %s -map_metadata 0 -map_chapters 0 "
                   L"-c:v libsvtav1 -preset %d -crf %d -pix_fmt yuv420p10le -svtav1-params tune=0 %s %s-progress pipe:1 -nostats \"%s\"",
              g_tools, src, sc, preset, crf, ac, mkv ? L"" : L"-movflags +faststart ", tmp);
    return RunFf(cmd, in, idx, IDLE_PRIORITY_CLASS);
}
// Paylaşım kopyası: her bilgisayarda, telefonda ve uygulamada ek ayar gerekmeden açılan H.264 + AAC MP4
static int EncodeShare(const wchar_t *src, const wchar_t *dst, const SqInfo *in, int idx) {
    static wchar_t cmd[MAX_PATH * 4];
    BOOL vOk = !_stricmp(in->vcodec, "h264") && !_stricmp(in->pixfmt, "yuv420p");
    BOOL aOk = !in->acodec[0] || !_stricmp(in->acodec, "aac") || !_stricmp(in->acodec, "mp3");
    int sh = in->w < in->h ? in->w : in->h;
    wchar_t vf[80] = L"";
    if (sh > 1080) wsprintfW(vf, in->w >= in->h ? L"-vf scale=-2:1080 " : L"-vf scale=1080:-2 ");   // 4K'yı 1080p'ye indir: her cihaz oynatır, dosya küçük kalır
    else if ((in->w | in->h) & 1) lstrcpyW(vf, L"-vf scale=trunc(iw/2)*2:trunc(ih/2)*2 ");
    if (vOk && !vf[0])
        wsprintfW(cmd, L"\"%s\\ffmpeg.exe\" -hide_banner -v error -y -i \"%s\" -map 0:V:0 -map 0:a:0? -c:v copy %s -sn -map_metadata 0 -movflags +faststart -progress pipe:1 -nostats \"%s\"",
                  g_tools, src, aOk ? L"-c:a copy" : L"-c:a aac -b:a 160k -ac 2", dst);
    else
        wsprintfW(cmd, L"\"%s\\ffmpeg.exe\" -hide_banner -v error -y -i \"%s\" -map 0:V:0 -map 0:a:0? %s-c:v libx264 -preset faster -crf 23 -profile:v high -pix_fmt yuv420p "
                       L"%s -sn -map_metadata 0 -movflags +faststart -progress pipe:1 -nostats \"%s\"",
                  g_tools, src, vf, aOk && in->acodec[0] && _stricmp(in->acodec, "mp3") ? L"-c:a copy" : L"-c:a aac -b:a 160k -ac 2", dst);
    return RunFf(cmd, in, idx, BELOW_NORMAL_PRIORITY_CLASS);
}
static int RunFf(const wchar_t *cmd, const SqInfo *in, int idx, DWORD prio) {
    HANDLE rd, job;
    PROCESS_INFORMATION pi;
    if (!StartTask(cmd, g_tools, prio, &rd, &job, &pi, &Q_job, &Q_exit)) return 1;
    int interrupted = 0;
    char buf[2048], line[256]; int ln = 0; DWORD got; int last = -1;
    while (ReadFile(rd, buf, sizeof(buf), &got, NULL) && got) {
        for (DWORD k = 0; k < got; k++) {
            if (buf[k] == '\n') { line[ln] = 0; ln = 0;
                if (!strncmp(line, "out_time_us=", 12) && in->dur > 0) {
                    int pct = (int)(_atoi64(line + 12) / 1e6 / in->dur * 100); if (pct > 99) pct = 99; if (pct < 0) pct = 0;
                    if (pct != last) { last = pct; PostMessageW(g_hwnd, WM_APP_SHRINK, 0, MAKELPARAM(pct, idx)); }
                }
            } else if (ln < 250) line[ln++] = buf[k];
        }
        if (prio == IDLE_PRIORITY_CLASS && RecBusy() && !interrupted) { interrupted = 1; TerminateJobObject(job, 1); }   // oyun/ekran kaydı başladı: işlemciyi bırak
    }
    CloseHandle(rd);
    WaitForSingleObject(pi.hProcess, 10000);
    DWORD code = 1; GetExitCodeProcess(pi.hProcess, &code);
    ReleaseTask(&Q_job); CloseHandle(pi.hProcess); CloseHandle(job);
    if (interrupted || Q_exit) return 2;
    return code == 0 ? 0 : 1;
}
// Keep the old file beside the new one until replacement succeeds.
static BOOL ReplaceMedia(const wchar_t *src, const wchar_t *tmp, const wchar_t *dst) {
    if (lstrcmpiW(src, dst)) {
        if (!MoveFileW(tmp, dst)) return FALSE;
        return ToRecycle(src);
    }
    wchar_t backup[MAX_PATH];
    if (wcslen(src) + 8 >= MAX_PATH) return FALSE;
    lstrcpyW(backup, src); wcscat(backup, L".vd-old");
    if (GetFileAttributesW(backup) != INVALID_FILE_ATTRIBUTES || GetLastError() != ERROR_FILE_NOT_FOUND) return FALSE;
    if (!ReplaceFileW(src, tmp, backup, 0, NULL, NULL)) {
        if (!FileExists(src) && FileExists(backup)) MoveFileW(backup, src);
        return FALSE;
    }
    ToRecycle(backup);
    return TRUE;
}

static void DoOne(const wchar_t *src, int mode, int idx) {
    SqInfo in;
    if (!FileExists(src) || !IsVideoExt(src) || !Inspect(src, &in) || in.dur < 1) { Q_done++; return; }
    if (mode == 3) {
        wchar_t base[MAX_PATH], dst[MAX_PATH], tmpS[MAX_PATH];
        lstrcpynW(base, src, MAX_PATH); { wchar_t *dot = wcsrchr(base, L'.'); if (dot && dot > wcsrchr(base, L'\\')) *dot = 0; }
        wsprintfW(dst, TR(L"%.240s (paylaşım).mp4"), base);
        for (int k = 2; FileExists(dst) && k < 100; k++) wsprintfW(dst, TR(L"%.240s (paylaşım %d).mp4"), base, k);
        wsprintfW(tmpS, L"%.240s.vd_paylasim.mp4", base);
        int r = EncodeShare(src, tmpS, &in, idx);
        if (r != 0 || !FSize(tmpS) || !MoveFileW(tmpS, dst)) { DeleteFileW(tmpS); Q_fail++; return; }
        lstrcpynW(Q_share, dst, MAX_PATH); Q_nshare++; Q_done++;
        return;
    }
    if (!Worth(&in, mode)) { Q_done++; return; }
    if (Playing(src)) { Q_fail++; return; }
    wchar_t dir[MAX_PATH], tmp[MAX_PATH], dst[MAX_PATH];
    lstrcpynW(dir, src, MAX_PATH); { wchar_t *bs = wcsrchr(dir, L'\\'); if (bs) *bs = 0; }
    const wchar_t *ext = wcsrchr(src, L'.');
    BOOL mkv = ext && !lstrcmpiW(ext, L".mkv");
    PathJoin(tmp, dir, mkv ? L".vd_kucultuluyor.mkv" : L".vd_kucultuluyor.mp4");
    lstrcpynW(dst, src, MAX_PATH); { wchar_t *dot = wcsrchr(dst, L'.'); if (dot && dot > wcsrchr(dst, L'\\')) *dot = 0; } wcscat(dst, mkv ? L".mkv" : L".mp4");
    int r = Encode(src, tmp, &in, mkv, TRUE, idx);
    if (r == 1) r = Encode(src, tmp, &in, mkv, FALSE, idx);   // altyazı biçimi uymadıysa altyazısız dene
    if (r == 2) {   // yarıda kesildi: sıranın başına geri koy
        DeleteFileW(tmp);
        if (!Q_exit) { EnterCriticalSection(&Qcs); if (Qn < SQ_MAX) { memmove(&Q[1], &Q[0], sizeof(SqItem) * Qn); lstrcpynW(Q[0].path, src, MAX_PATH); Q[0].mode = mode; Qn++; Q_idx--; Q_cur[0] = 0; SaveQueue(); } LeaveCriticalSection(&Qcs); }
        return;
    }
    ULONGLONG a = FSize(src), b = FSize(tmp);
    if (r != 0 || !b) { DeleteFileW(tmp); Q_fail++; return; }
    double keep = mode == 0 ? 0.92 : 0.85;   // kazanç küçükse uğraşmaya değmez, orijinal kalsın
    if (b >= a * keep) { DeleteFileW(tmp); Q_done++; return; }
    SqInfo output;
    if (!Inspect(tmp, &output) || !isfinite(output.dur) || output.dur <= 0 ||
        output.dur + 0.5 < in.dur || (in.acodec[0] && !output.acodec[0])) {
        DeleteFileW(tmp); Q_fail++; return;
    }
    BOOL same = !lstrcmpiW(src, dst);
    if (mode != 0 && same) {   // programın az önce ürettiği dosya: doğrudan yerine koy
        if (!MoveFileExW(tmp, src, MOVEFILE_REPLACE_EXISTING)) { DeleteFileW(tmp); Q_fail++; return; }
        MetaReprobe(src);
    } else {
        if (!same && FileExists(dst)) { DeleteFileW(tmp); Q_fail++; return; }
        if (!ReplaceMedia(src, tmp, dst)) { if (FileExists(src)) DeleteFileW(tmp); Q_fail++; return; }
        if (!same) {
            MetaMoved(src, dst);
            wchar_t (*mv)[MAX_PATH] = malloc(2 * sizeof(*mv));   // elle verilen sıra: kayıt yalnızca arayüz iş parçacığında değişir
            if (mv) { lstrcpynW(mv[0], src, MAX_PATH); lstrcpynW(mv[1], dst, MAX_PATH); if (!PostMessageW(g_hwnd, WM_APP_SHRINK, 2, (LPARAM)mv)) free(mv); }
        }
        MetaReprobe(dst);
    }
    Q_saved += (LONGLONG)(a - b); Q_done++;
}
static DWORD WINAPI Worker(LPVOID unused) {
    (void)unused;
    VdBackgroundThread(IDLE_PRIORITY_CLASS);
    for (;;) {
        WaitForSingleObject(Qev, 5000);
        if (Q_exit) return 0;
        if (!g_ready) continue;
        for (;;) {
            if (Q_exit) return 0;
            while (RecBusy() && !Q_exit) Sleep(2000);   // kayıt sırasında işlemciyi oyuna/kayda bırak
            SqItem it;
            EnterCriticalSection(&Qcs);
            if (!Qn) { LeaveCriticalSection(&Qcs); break; }
            it = Q[0]; memmove(&Q[0], &Q[1], sizeof(SqItem) * (Qn - 1)); Qn--;
            lstrcpynW(Q_cur, it.path, MAX_PATH); Q_curMode = it.mode; Q_busy = 1; Q_idx++;
            LeaveCriticalSection(&Qcs);
            PostMessageW(g_hwnd, WM_APP_SHRINK, 0, MAKELPARAM(0, Q_idx));
            DoOne(it.path, it.mode, Q_idx);
            EnterCriticalSection(&Qcs);
            if (!Q_exit) Q_cur[0] = 0;
            SaveQueue();
            LeaveCriticalSection(&Qcs);
            if (Q_exit) return 0;
        }
        if (Q_busy) { Q_busy = 0; PostMessageW(g_hwnd, WM_APP_SHRINK, 1, 0); }
    }
}
void ShrinkInit(void) {
    Q = (SqItem *)calloc(SQ_MAX, sizeof(SqItem));
    InitializeCriticalSection(&Qcs);
    if (!Q) return;
    Qev = CreateEventW(NULL, FALSE, FALSE, NULL);
    if (!Qev) { free(Q); Q = NULL; return; }
    PathJoin(Q_file, g_root, L".vd\\kucult.txt");
    HANDLE f = CreateFileW(Q_file, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    if (f != INVALID_HANDLE_VALUE) {   // önceki oturumdan kalan işler
        static char buf[SQ_MAX * (MAX_PATH * 3 + 4)]; DWORD rd = 0; ReadFile(f, buf, sizeof(buf) - 1, &rd, NULL); buf[rd] = 0; CloseHandle(f);
        char *line = buf;
        while (*line && Qn < SQ_MAX) {
            char *nl = strchr(line, '\n'); if (nl) *nl = 0;
            char *t = strchr(line, '\t');
            if (t) { *t = 0; wchar_t *w = FromUtf8(t + 1); if (FileExists(w)) { lstrcpynW(Q[Qn].path, w, MAX_PATH); Q[Qn].mode = atoi(line); Qn++; } free(w); }
            if (!nl) break;
            line = nl + 1;
        }
        Q_total = Qn;
    }
    HANDLE worker = CreateThread(NULL, 0, Worker, NULL, 0, NULL);
    if (!worker) { free(Q); Q = NULL; Qn = 0; CloseHandle(Qev); Qev = NULL; return; }
    CloseHandle(worker);
    if (Qn) SetEvent(Qev);
}
void ShrinkOnMsg(WPARAM w, LPARAM l) {
    if (w == 2) { wchar_t (*mv)[MAX_PATH] = (void *)l; OrdRename(mv[0], mv[1]); free(mv); return; }
    if (w == 0) {
        if (RecBusy()) return;   // kayıt panelinin yazılarını ezme
        wchar_t t[512]; int pct = LOWORD(l), idx = HIWORD(l);
        if (Q_curMode == 3) wsprintfW(t, TR(L"Paylaşım kopyası hazırlanıyor (H.264 MP4)... %%%d"), pct);
        else if (Q_total > 1) wsprintfW(t, TR(L"Videolar küçültülüyor (AV1): %d / %d  ·  %%%d   –  arka planda, bilgisayarı yavaşlatmadan"), idx, Q_total, pct);
        else wsprintfW(t, TR(L"Video küçültülüyor (AV1)... %%%d   –  arka planda, bilgisayarı yavaşlatmadan"), pct);
        SetStatusText(t); return;
    }
    MetaSaveSoon(); MetaKick(); LibRefresh();
    if (Q_nshare && Q_share[0]) {   // paylaşım kopyası: klasörde göster ve dosyayı panoya koy (WhatsApp, Discord, e-postaya Ctrl+V)
        size_t L = wcslen(Q_share);
        HGLOBAL g = GlobalAlloc(GMEM_MOVEABLE | GMEM_ZEROINIT, sizeof(DROPFILES) + (L + 2) * sizeof(wchar_t));
        BOOL copied = FALSE;
        if (g) {
            DROPFILES *df = (DROPFILES *)GlobalLock(g);
            if (df) {
                df->pFiles = sizeof(DROPFILES); df->fWide = TRUE;
                memcpy((char *)df + sizeof(DROPFILES), Q_share, L * sizeof(wchar_t)); GlobalUnlock(g);
                if (OpenClipboard(g_hwnd)) {
                    copied = EmptyClipboard() && SetClipboardData(CF_HDROP, g);
                    CloseClipboard();
                }
            }
            if (!copied) GlobalFree(g);
        }
        wchar_t arg[MAX_PATH + 20]; wsprintfW(arg, L"/select,\"%s\"", Q_share);
        ExplorerOpen(arg);
        if (!copied) SetStatusText(Q_share);
        else SetStatusText(TR(L"Paylaşım kopyası hazır ve panoya kopyalandı: WhatsApp, Discord ya da e-postaya Ctrl+V ile yapıştırabilirsin. Her bilgisayarda ek ayar gerekmeden açılır."));
        Q_nshare = 0; Q_share[0] = 0;
        if (Q_done + Q_fail <= 1) return;
    }
    wchar_t sz[32], t[300]; FmtSize((ULONGLONG)(Q_saved > 0 ? Q_saved : 0), sz);
    if (Q_fail) wsprintfW(t, TR(L"Küçültme bitti. Kazanılan yer: %s. %d dosya küçültülemedi (açık olabilir)."), sz, Q_fail);
    else if (Q_saved > 0) wsprintfW(t, TR(L"Küçültme bitti. Kazanılan yer: %s."), sz);
    else wsprintfW(t, TR(L"Dosyalar zaten verimli sıkıştırılmış, değiştirilmedi."));
    if (!RecBusy()) SetStatusText(t);
}

// ---------- eski kayıtların renk etiketi onarımı (kayıpsız) ----------
// 5.3-5.9.6 arası Intel QSV ile alınan kayıtlar sınırlı aralıkta (16-235) kodlanıp "tam aralık" diye etiketlenmişti:
// oynatıcılar siyahı gri, beyazı kirli gösteriyordu. Görüntüye dokunmadan yalnızca etiket düzeltilir (yeniden kodlama yok, kalite kaybı yok).
// Güvenlik: yalnızca programın kendi kayıtları (ad "Kayıt " / "Anlık tekrar " ile başlar), H.264/HEVC, "tam aralık" etiketli ve
// gerçek parlaklık değerleri sınırlı aralıkta olanlar (en parlak nokta 250'yi geçmiyorsa) onarılır. Orijinal Geri Dönüşüm Kutusu'na gider.
static BOOL CfLimited(const wchar_t *p, char *codec) {
    static wchar_t cmd[MAX_PATH * 3];
    wsprintfW(cmd, L"\"%s\\ffprobe.exe\" -v error -select_streams v:0 -show_entries stream=codec_name,color_range -of csv=p=0 \"%s\"", g_tools, p);
    char *o = RunCapture(cmd, g_tools, 20000); if (!o) return FALSE;
    BOOL pc = strstr(o, ",pc") != NULL; codec[0] = 0;
    if (!strncmp(o, "hevc", 4)) lstrcpyA(codec, "hevc"); else if (!strncmp(o, "h264", 4)) lstrcpyA(codec, "h264");
    free(o);
    if (!pc || !codec[0]) return FALSE;
    wsprintfW(cmd, L"\"%s\\ffmpeg.exe\" -hide_banner -v error -t 60 -i \"%s\" -an -vf \"fps=1,signalstats,metadata=print:file=-\" -f null -", g_tools, p);
    o = RunCapture(cmd, g_tools, 120000); if (!o) return FALSE;
    // Gerçek tam aralıklı görüntüde karelerin çoğu siyahta 0'a, beyazda 255'e dayanır. Sınırlı aralıkta (16-235) yalnızca
    // sıkıştırma taşmasıyla birkaç kare sınırı aşar. Karelerin en fazla %10'u aşıyorsa veri sınırlı aralıktadır.
    int n = 0, over = 0, mn = 255;
    for (char *q = o; *q; ) {
        char *e = strchr(q, '\n'); if (e) *e = 0;
        char *k;
        if ((k = strstr(q, "signalstats.YMIN="))) mn = atoi(k + 17);
        else if ((k = strstr(q, "signalstats.YMAX="))) { int mx = atoi(k + 17); n++; if (mx > 250 || mn < 5) over++; mn = 255; }
        if (!e) break; q = e + 1;
    }
    free(o);
    return n > 0 && over * 10 <= n;
}
static DWORD WINAPI ColorFixThread(LPVOID a) {
    (void)a;
    VdBackgroundThread(IDLE_PRIORITY_CLASS);
    Sleep(90000);
    wchar_t pat[MAX_PATH]; PathJoin(pat, g_dirR, L"*.mp4");
    WIN32_FIND_DATAW fd; HANDLE h = FindFirstFileW(pat, &fd); if (h == INVALID_HANDLE_VALUE) { SaveSettingInt(L"RenkOnarim2", 1); return 0; }
    int fixedN = 0;
    do {
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
        if (wcsncmp(fd.cFileName, L"Kayıt ", 6) && wcsncmp(fd.cFileName, L"Anlık tekrar ", 13)) continue;
        if (RecBusy()) { Sleep(60000); }
        wchar_t src[MAX_PATH], tmp[MAX_PATH]; char codec[8];
        PathJoin(src, g_dirR, fd.cFileName);
        if (Playing(src) || !CfLimited(src, codec)) continue;
        PathJoin(tmp, g_dirR, L".vd_renk_onarim.mp4");
        static wchar_t cmd[MAX_PATH * 4];
        wsprintfW(cmd, L"\"%s\\ffmpeg.exe\" -hide_banner -v error -y -i \"%s\" -map 0 -c copy -bsf:v %S_metadata=video_full_range_flag=0:colour_primaries=1:transfer_characteristics=1:matrix_coefficients=1 "
                       L"-color_range tv -colorspace bt709 -color_primaries bt709 -color_trc bt709 -map_metadata 0 -movflags +faststart \"%s\"", g_tools, src, codec, tmp);
        if (RunHidden(cmd, g_tools, 600000) != 0) { DeleteFileW(tmp); continue; }
        ULONGLONG a1 = FSize(src), b1 = FSize(tmp);
        if (!b1 || b1 < a1 / 2) { DeleteFileW(tmp); continue; }
        FILETIME ct, at, wt; HANDLE sf = CreateFileW(src, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
        BOOL tOk = sf != INVALID_HANDLE_VALUE && GetFileTime(sf, &ct, &at, &wt); if (sf != INVALID_HANDLE_VALUE) CloseHandle(sf);
        if (!ReplaceMedia(src, tmp, src)) { if (FileExists(src)) DeleteFileW(tmp); continue; }
        if (tOk) { HANDLE df = CreateFileW(src, FILE_WRITE_ATTRIBUTES, 0, NULL, OPEN_EXISTING, 0, NULL); if (df != INVALID_HANDLE_VALUE) { SetFileTime(df, &ct, &at, &wt); CloseHandle(df); } }
        MetaReprobe(src); fixedN++;
#ifdef VD_TEST
        { char *u = ToUtf8(fd.cFileName); char b[400]; snprintf(b, sizeof b, "RENK onarildi: %s", u); TestLog(b); free(u); }
#endif
    } while (FindNextFileW(h, &fd));
    FindClose(h);
    SaveSettingInt(L"RenkOnarim2", 1);
    (void)fixedN;
#ifdef VD_TEST
    { char b[64]; snprintf(b, sizeof b, "RENK bitti n=%d", fixedN); TestLog(b); }
#endif
    return 0;
}
void ColorFixAsync(void) { if (GetSettingInt(L"RenkOnarim2", 0)) return; HANDLE t = CreateThread(NULL, 0, ColorFixThread, NULL, 0, NULL); if (t) CloseHandle(t); }
