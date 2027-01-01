// VideoDownloader - yapay zeka ile 4K'ya yükseltme
// Real-ESRGAN (BSD-3, https://github.com/xinntao/Real-ESRGAN) ncnn-vulkan sürümü kullanılır: her ekran kartında (NVIDIA/AMD/Intel) Vulkan ile çalışır.
// Programın içine gömülmez: ilk kullanımda resmi GitHub sürümünden (~45 MB) %LOCALAPPDATA%\VideoDownloader\esrgan altına indirilir.
// İşleyiş: video küçük parçalar halinde (≈2 sn) karelere ayrılır, kareler yapay zekayla büyütülür, parça 4K olarak kodlanır,
// geçici kareler silinir (disk dolmaz). Sonunda parçalar birleştirilip orijinal ses eklenir: "<ad> (4K).mp4". Orijinal dosyaya dokunulmaz.
#include "common.h"
#include "resume.h"
#include <shlobj.h>

#define ESR_URL L"https://github.com/xinntao/Real-ESRGAN/releases/download/v0.2.5.0/realesrgan-ncnn-vulkan-20220424-windows.zip"
#define CHUNK 48   // parça başına kare (geçici disk kullanımı küçük kalsın)

static volatile LONG U_busy = 0, U_stop = 0;
static HANDLE U_job = NULL;
static wchar_t U_src[MAX_PATH], U_out[MAX_PATH], U_err[400];
static int U_best = 0;

static void EsrDir(wchar_t *out) {
    wchar_t *la = NULL; out[0] = 0;
    if (SUCCEEDED(SHGetKnownFolderPath(&FOLDERID_LocalAppData, 0, NULL, &la))) { PathJoin(out, la, L"VideoDownloader\\esrgan"); CoTaskMemFree(la); }
}
static BOOL EsrExe(wchar_t *exe) { wchar_t d[MAX_PATH]; EsrDir(d); PathJoin(exe, d, L"realesrgan-ncnn-vulkan.exe"); return FileExists(exe); }
BOOL UpsBusy(void) { return U_busy != 0; }
void UpsCancel(void) { StopTask(&U_job, &U_stop, TRUE); }

// gizli çalıştır; iptal edilebilir. out: çıktının son kısmı (hata mesajı için)
void TestLog(const char *s);
static int Run(const wchar_t *cmd, const wchar_t *cwd, char *out, int cap) {
#ifdef VD_TEST
    { char *u = ToUtf8(cmd); char b[1000]; snprintf(b, sizeof b, "UPS run %.900s", u ? u : ""); free(u); TestLog(b); }
#endif
    if (out && cap > 0) out[0] = 0;
    HANDLE rd, job;
    PROCESS_INFORMATION pi;
    if (!StartTask(cmd, cwd, BELOW_NORMAL_PRIORITY_CLASS, &rd, &job, &pi, &U_job, &U_stop)) return -1;
    char buf[4096]; DWORD got; int n = 0;
    while (ReadFile(rd, buf, sizeof(buf), &got, NULL) && got) {
        if (out && cap > 1) for (DWORD k = 0; k < got; k++) { if (n >= cap - 1) { memmove(out, out + cap / 2, cap / 2); n -= cap / 2; } out[n++] = buf[k]; }
    }
    if (out && cap) out[n < cap ? n : cap - 1] = 0;
    CloseHandle(rd);
    WaitForSingleObject(pi.hProcess, INFINITE);
    DWORD code = 1; GetExitCodeProcess(pi.hProcess, &code);
    ReleaseTask(&U_job); CloseHandle(pi.hProcess); CloseHandle(job);
#ifdef VD_TEST
    { char b[700]; snprintf(b, sizeof b, "UPS exit %d: %.600s", (int)code, out ? out : ""); TestLog(b); }
#endif
    return U_stop ? -2 : (int)code;
}
static void ClearDir(const wchar_t *dir) {   // yalnızca bizim geçici karelerimiz
    wchar_t pat[MAX_PATH]; PathJoin(pat, dir, L"*.png");
    WIN32_FIND_DATAW fd; HANDLE h = FindFirstFileW(pat, &fd);
    if (h == INVALID_HANDLE_VALUE) return;
    do { wchar_t p[MAX_PATH]; PathJoin(p, dir, fd.cFileName); DeleteFileW(p); } while (FindNextFileW(h, &fd));
    FindClose(h);
}
static int CountPng(const wchar_t *dir) {
    wchar_t pat[MAX_PATH]; PathJoin(pat, dir, L"*.png"); int n = 0;
    WIN32_FIND_DATAW fd; HANDLE h = FindFirstFileW(pat, &fd);
    if (h == INVALID_HANDLE_VALUE) return 0;
    do n++; while (FindNextFileW(h, &fd));
    FindClose(h); return n;
}

// ---------- Real-ESRGAN indir ----------
static BOOL Install(void) {
    wchar_t dir[MAX_PATH], zip[MAX_PATH], exe[MAX_PATH]; EsrDir(dir); SHCreateDirectoryExW(NULL, dir, NULL);
    PathJoin(zip, dir, L"esrgan-indirme.zip");
    HINTERNET net = InternetOpenW(L"VideoDownloader", INTERNET_OPEN_TYPE_PRECONFIG, NULL, NULL, 0);
    if (!net) { lstrcpyW(U_err, TR(L"İnternete bağlanılamadı.")); return FALSE; }
    { DWORD to = 60000; InternetSetOptionW(net, INTERNET_OPTION_RECEIVE_TIMEOUT, &to, sizeof(to)); InternetSetOptionW(net, INTERNET_OPTION_CONNECT_TIMEOUT, &to, sizeof(to)); }
    HANDLE f = CreateFileW(zip, GENERIC_WRITE, 0, NULL, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (f == INVALID_HANDLE_VALUE) { InternetCloseHandle(net); lstrcpyW(U_err, TR(L"Dosya yazılamadı.")); return FALSE; }
    LARGE_INTEGER zero = {0}, position = {0};
    BOOL positioned = SetFilePointerEx(f, zero, &position, FILE_END);
    long long tot = position.QuadPart, size = 0;
    static BYTE buf[1 << 16]; DWORD got; int lastPct = -1; BOOL ok = FALSE;
    for (int attempt = 0; attempt < 30 && positioned && !ok && !U_stop; attempt++) {
        wchar_t hdr[80] = L""; if (tot > 0) swprintf(hdr, 80, L"Range: bytes=%lld-\r\n", tot);
        HINTERNET u = InternetOpenUrlW(net, ESR_URL, hdr[0] ? hdr : NULL, (DWORD)wcslen(hdr), INTERNET_FLAG_RELOAD | INTERNET_FLAG_NO_CACHE_WRITE | INTERNET_FLAG_SECURE, 0);
        if (!u) { Sleep(3000); continue; }
        long long end = 0;
        int partStatus = PreparePart(u, f, &tot, &size, &end);
        if (partStatus != PART_READ) {
            InternetCloseHandle(u);
            if (partStatus == PART_FAIL) break;
            Sleep(3000);
            continue;
        }
        BOOL broke = FALSE;
        for (;;) {
            if (U_stop) { broke = TRUE; break; }
            if (!InternetReadFile(u, buf, sizeof(buf), &got)) { broke = TRUE; break; }
            if (!got) break;
            if (end && got > end - tot) { broke = TRUE; break; }
            DWORD wr; if (!WriteFile(f, buf, got, &wr, NULL) || wr != got) { broke = TRUE; attempt = 99; break; }
            tot += got;
            int pct = size > 0 ? (int)(tot * 100 / size) : 0;
            if (pct != lastPct) { lastPct = pct; PostMessageW(g_hwnd, WM_APP_UPS, 1, pct); }
        }
        InternetCloseHandle(u);
        if (!broke && (!size || tot == size)) ok = TRUE; else if (!U_stop) Sleep(2000);
    }
    if (ok && !FlushFileBuffers(f)) ok = FALSE;
    if (!CloseHandle(f)) ok = FALSE;
    InternetCloseHandle(net);
    if (!ok || tot < (20 << 20)) { if (!U_stop) lstrcpyW(U_err, TR(L"Yapay zeka modeli indirilemedi. Tekrar denediğinde kaldığı yerden devam eder.")); return FALSE; }
    wchar_t sys[MAX_PATH], cmd[MAX_PATH * 3 + 64]; GetSystemDirectoryW(sys, MAX_PATH);
    wsprintfW(cmd, L"\"%s\\tar.exe\" -xf \"%s\" -C \"%s\"", sys, zip, dir);
    Run(cmd, dir, NULL, 0);
    if (U_stop) return FALSE;
    if (!EsrExe(exe)) {
        ShellUnzip(zip, dir);
    }
    DeleteFileW(zip);
    if (!EsrExe(exe)) { lstrcpyW(U_err, TR(L"Yapay zeka modeli indirildi ama açılamadı.")); return FALSE; }
    return TRUE;
}

// ---------- yükseltme ----------
static int Probe(const wchar_t *p, int *w, int *h, double *fps, double *dur, int *audio) {
    static wchar_t cmd[MAX_PATH * 3];
    *w = *h = 0; *fps = 30; *dur = 0; *audio = 0;
    wsprintfW(cmd, L"\"%s\\ffprobe.exe\" -v error -select_streams V:0 -show_entries stream=width,height,avg_frame_rate:stream_side_data=rotation:format=duration -of default=nw=1 \"%s\"", g_tools, p);
    char *o = RunCapture(cmd, g_tools, 30000); if (!o) return 0;
    char *s;
    if ((s = strstr(o, "width="))) *w = atoi(s + 6);
    if ((s = strstr(o, "height="))) *h = atoi(s + 7);
    if ((s = strstr(o, "avg_frame_rate="))) { int a = 0, b = 1; sscanf(s + 15, "%d/%d", &a, &b); if (a > 0 && b > 0) *fps = (double)a / b; }
    if ((s = strstr(o, "duration="))) *dur = atof(s + 9);
    if (RotatedQuarter(o)) { int t = *w; *w = *h; *h = t; }
    free(o);
    wsprintfW(cmd, L"\"%s\\ffprobe.exe\" -v error -select_streams a:0 -show_entries stream=codec_name -of csv=p=0 \"%s\"", g_tools, p);
    o = RunCapture(cmd, g_tools, 30000); if (o) { *audio = o[0] > ' '; free(o); }
    if (*fps <= 0 || *fps > 240) *fps = 30;
    return *w > 0 && *h > 0 && *dur > 0;
}
static int U_enc = 0;   // 0 NVENC HEVC, 1 Intel QSV HEVC, 2 AMD AMF HEVC, 3 yazılım (x264)
static void EncArgs(wchar_t *o, int e) {
    if (e == 0) lstrcpyW(o, L"-pix_fmt yuv420p -c:v hevc_nvenc -preset p5 -tune hq -rc vbr -cq 22 -b:v 0 -profile:v main");
    else if (e == 1) lstrcpyW(o, L"-pix_fmt nv12 -c:v hevc_qsv -profile:v main -preset medium -global_quality 22");
    else if (e == 2) lstrcpyW(o, L"-pix_fmt yuv420p -c:v hevc_amf -quality quality -rc cqp -qp_i 20 -qp_p 22");
    else lstrcpyW(o, L"-pix_fmt yuv420p -c:v libx264 -preset fast -crf 18");
}
// Budget working files against both available RAM and free temporary disk.
static int BatchFrames(int w,int h,int scale,ULONGLONG ram,ULONGLONG disk) {
    if (w<=0 || h<=0 || w>32768 || h>32768 || scale<2 || scale>4) return 0;
    ULONGLONG frame=(ULONGLONG)w*h*4*(1+scale*scale);
    ULONGLONG count=ram/4/frame, onDisk=disk/2/frame;
    if (count<1) count=1;
    if (count>onDisk) count=onDisk;
    return count>CHUNK ? CHUNK : (int)count;
}
static DWORD WINAPI UpsThread(LPVOID a) {
    (void)a;
    U_err[0] = 0;
    wchar_t exe[MAX_PATH];
    if (!EsrExe(exe) && !Install()) goto done;
    EsrExe(exe);
    int w, h, aud; double fps, dur;
    if (!Probe(U_src, &w, &h, &fps, &dur, &aud)) { lstrcpyW(U_err, TR(L"Video okunamadı.")); goto done; }
    int sh = w < h ? w : h;
    // hedef: kısa kenar 2160 (yatay videoda 3840x2160)
    int ow, oh;
    if (w >= h) { oh = 2160; ow = ((int)((double)w * 2160 / h + 1)) & ~1; } else { ow = 2160; oh = ((int)((double)h * 2160 / w + 1)) & ~1; }
    if (ow > 3830 && ow < 3850) ow = 3840;   // 854x480 gibi "neredeyse 16:9" boyutlar tam 4K UHD olsun
    if (oh > 3830 && oh < 3850) oh = 3840;
    double need = 2160.0 / sh;
    const wchar_t *model; int sc;
    if (U_best) { model = L"realesrgan-x4plus"; sc = 4; }
    else { model = L"realesr-animevideov3"; sc = need <= 2.05 ? 2 : need <= 3.05 ? 3 : 4; }
    double ofps = fps > 60.5 ? 60 : fps;
    int total = (int)(dur * ofps + 0.5); if (total < 1) total = 1;
    wchar_t tmp[MAX_PATH], tin[MAX_PATH], tout[MAX_PATH], tseg[MAX_PATH], list[MAX_PATH];
    GetTempPathW(MAX_PATH, tmp); wcscat(tmp, L"VideoDownloader4K");
    PathJoin(tin, tmp, L"kare"); PathJoin(tout, tmp, L"buyuk"); PathJoin(tseg, tmp, L"parca"); PathJoin(list, tmp, L"liste.txt");
    SHCreateDirectoryExW(NULL, tin, NULL); SHCreateDirectoryExW(NULL, tout, NULL); SHCreateDirectoryExW(NULL, tseg, NULL);
    ClearDir(tin); ClearDir(tout);
    HANDLE lf = CreateFileW(list, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    if (lf == INVALID_HANDLE_VALUE) { lstrcpyW(U_err, TR(L"Geçici klasör yazılamadı.")); goto done; }
    static wchar_t cmd[MAX_PATH * 6]; static char outb[4096];
    wchar_t enc[200]; U_enc = GetSettingInt(L"YukseltKodlayici", 0); if (U_enc < 0 || U_enc > 3) U_enc = 0;
    DWORD t0 = GetTickCount(); int done = 0, nseg = 0;
    wchar_t esrDir[MAX_PATH]; EsrDir(esrDir);
    // Ekran kartı seçimi: Optimus dizüstülerde Vulkan listesinde önce Intel gelebilir; NVIDIA (ya da AMD RX) kartı seç.
    int gpu = GetSettingInt(L"YukseltGpu", -2);
    if (gpu == -2) {
        wchar_t jpg[MAX_PATH], tp[MAX_PATH]; PathJoin(jpg, esrDir, L"input2.jpg"); PathJoin(tp, tmp, L"gpu.png");
        wsprintfW(cmd, L"\"%s\" -i \"%s\" -o \"%s\" -n realesr-animevideov3 -s 2", exe, jpg, tp);
        Run(cmd, esrDir, outb, sizeof outb); DeleteFileW(tp);
        gpu = -1;
        for (char *p = outb; *p; p++) {
            if (p[0] == '[' && p[1] >= '0' && p[1] <= '9' && p[2] == ' ' && (p == outb || p[-1] == '\n')) {
                char *e = strchr(p, ']'); if (!e) break;
                char nm[200]; int L = (int)(e - p) < 199 ? (int)(e - p) : 199; memcpy(nm, p, L); nm[L] = 0;
                if (strstr(nm, "NVIDIA")) { gpu = p[1] - '0'; break; }
                if (gpu < 0 && (strstr(nm, " RX ") || strstr(nm, "Arc"))) gpu = p[1] - '0';
            }
        }
        SaveSettingInt(L"YukseltGpu", gpu);
    }
    wchar_t garg[16] = L""; if (gpu >= 0) wsprintfW(garg, L"-g %d", gpu);
    BOOL reduced=FALSE;
    while (done < total && !U_stop) {
        while (RecBusy() && !U_stop) Sleep(2000);
#ifdef VD_TEST
        TestLog("UPS chunk");
#endif   // oyun/ekran kaydı sırasında ekran kartını bırak
        if (U_stop) break;
        MEMORYSTATUSEX mem={.dwLength=sizeof(mem)};
        ULARGE_INTEGER disk;
        ULONGLONG ram=GlobalMemoryStatusEx(&mem)?mem.ullAvailPhys:1024ULL<<20;
        ULONGLONG space=GetDiskFreeSpaceExW(tmp,&disk,NULL,NULL)?disk.QuadPart:2048ULL<<20;
        int batch=BatchFrames(w,h,sc,ram,space);
        if (!batch) { lstrcpyW(U_err,TR(L"Geçici klasör yazılamadı.")); break; }
        int n=min(total-done,batch);
        double ss = done / ofps;
        // 1) kareleri çıkar
        swprintf(cmd, MAX_PATH * 6, L"\"%ls\\ffmpeg.exe\" -hide_banner -v error -y -ss %.4f -i \"%ls\" -an -sn -vf fps=%.5f -frames:v %d -start_number 0 \"%ls\\%%06d.png\"",
                  g_tools, ss, U_src, ofps, n, tin);
        int r = Run(cmd, g_tools, outb, sizeof outb);
        int got = CountPng(tin);
        if (r == -2) break;
        if (got == 0) { if (done > total * 0.97) break; lstrcpyW(U_err, TR(L"Videodan kare alınamadı.")); break; }
        // 2) yapay zekayla büyüt
        for (;;) {
            const wchar_t *opts=reduced?L"-t 64 -j 1:1:1":ram<(2ULL<<30)?L"-t 128 -j 1:1:1":L"-j 1:2:2";
            swprintf(cmd,ARRAYSIZE(cmd),L"\"%ls\" -i \"%ls\" -o \"%ls\" -n %ls -s %d -f png %ls %ls",
                exe,tin,tout,model,sc,opts,garg);
            r=Run(cmd,esrDir,outb,sizeof outb);
            if (r==-2 || U_stop || (r==0 && CountPng(tout)==got) || reduced) break;
            // Retry this batch once, retaining the model and selected adapter.
            reduced=TRUE; ClearDir(tout);
        }
        if (r==-2 || U_stop) break;
        if (r!=0 || CountPng(tout)!=got) {
            wchar_t *m = FromUtf8(outb);
            wsprintfW(U_err, TR(L"Yapay zeka büyütmesi çalışmadı (ekran kartı Vulkan desteklemiyor olabilir).\n\n%.200s"), m ? m : L""); free(m); break;
        }
        // 3) 4K olarak kodla (ilk parçada bu bilgisayarda çalışan kodlayıcı seçilir)
        wchar_t seg[MAX_PATH]; wsprintfW(seg, L"%s\\%05d.mkv", tseg, nseg);
        for (;;) {
            EncArgs(enc, U_enc);
            swprintf(cmd, MAX_PATH * 6, L"\"%ls\\ffmpeg.exe\" -hide_banner -v error -y -framerate %.5f -start_number 0 -i \"%ls\\%%06d.png\" -vf scale=%d:%d:flags=lanczos %ls \"%ls\"",
                      g_tools, ofps, tout, ow, oh, enc, seg);
            r = Run(cmd, g_tools, outb, sizeof outb);
            if (r == 0 || r == -2 || U_enc >= 3) break;
            U_enc++;
        }
        if (r == -2) break;
        if (r != 0) { lstrcpyW(U_err, TR(L"4K video kodlanamadı.")); break; }
        SaveSettingInt(L"YukseltKodlayici", U_enc);
        char line[64]; int L = snprintf(line, sizeof line, "file 'parca/%05d.mkv'\n", nseg);   // listeye göreli: klasör adındaki ' işareti listeyi bozmasın
        DWORD wr; WriteFile(lf, line, L, &wr, NULL);
        nseg++; done += got;
        ClearDir(tin); ClearDir(tout);
        DWORD el = GetTickCount() - t0;
        int pct = (int)((double)done * 100 / total); if (pct > 99) pct = 99;
        int left = done > 0 ? (int)((double)el / done * (total - done) / 1000) : 0;   // saniye
        PostMessageW(g_hwnd, WM_APP_UPS, 2, MAKELPARAM(pct, left / 60 > 65535 ? 65535 : left / 60 + (left % 60 >= 30)));
        if (got < n) break;   // video bitti
    }
    CloseHandle(lf);
    ClearDir(tin); ClearDir(tout);
    if (!U_stop && !U_err[0] && nseg > 0) {
        PostMessageW(g_hwnd, WM_APP_UPS, 3, 0);
        wchar_t base[MAX_PATH], part[MAX_PATH];
        lstrcpynW(base, U_src, MAX_PATH); { wchar_t *dot = wcsrchr(base, L'.'); if (dot && dot > wcsrchr(base, L'\\')) *dot = 0; }
        wsprintfW(U_out, L"%.240s (4K).mp4", base);
        for (int k = 2; FileExists(U_out) && k < 100; k++) wsprintfW(U_out, L"%.240s (4K %d).mp4", base, k);
        wsprintfW(part, L"%.240s.vd_4k.mp4", base);
        wsprintfW(cmd, L"\"%s\\ffmpeg.exe\" -hide_banner -v error -y -f concat -safe 0 -i \"%s\" -i \"%s\" -map 0:v:0 %s -c:v copy %s %s -map_metadata 1 -movflags +faststart \"%s\"",
                  g_tools, list, U_src, aud ? L"-map 1:a:0" : L"", U_enc < 3 ? L"-tag:v hvc1" : L"", aud ? L"-c:a aac -b:a 192k -shortest" : L"", part);
        int r = Run(cmd, g_tools, outb, sizeof outb);
        if (r != 0 || !FileExists(part) || !MoveFileW(part, U_out)) { DeleteFileW(part); if (!U_stop) lstrcpyW(U_err, TR(L"Parçalar birleştirilemedi.")); }
    }
    // geçici parçaları sil (bizim ürettiğimiz dosyalar)
    for (int i = 0; i < nseg; i++) { wchar_t seg[MAX_PATH]; wsprintfW(seg, L"%s\\%05d.mkv", tseg, i); DeleteFileW(seg); }
    DeleteFileW(list);
done:
    PostMessageW(g_hwnd, WM_APP_UPS, 0, 0);
    return 0;
}

void UpsOnMsg(WPARAM w, LPARAM l) {
    wchar_t t[300];
#ifdef VD_TEST
    { char b[600]; char *e = ToUtf8(U_err); snprintf(b, sizeof b, "UPS msg %d lo=%d hi=%d enc=%d err=%s", (int)w, LOWORD(l), HIWORD(l), U_enc, e ? e : ""); free(e); TestLog(b); }
#endif
    if (w == 1) { wsprintfW(t, TR(L"Yapay zeka modeli indiriliyor (Real-ESRGAN, yalnızca ilk seferde)... %%%d"), (int)l); if (!RecBusy()) SetStatusText(t); return; }
    if (w == 2) {
        int pct = LOWORD(l), m = HIWORD(l);
        if (m >= 120) wsprintfW(t, TR(L"4K'ya yükseltiliyor (yapay zeka)... %%%d  ·  kalan yaklaşık %d sa %d dk"), pct, m / 60, m % 60);
        else wsprintfW(t, TR(L"4K'ya yükseltiliyor (yapay zeka)... %%%d  ·  kalan yaklaşık %d dk"), pct, m < 1 ? 1 : m);
        if (!RecBusy()) SetStatusText(t); return;
    }
    if (w == 3) { SetStatusText(TR(L"4K video birleştiriliyor...")); return; }
    InterlockedExchange(&U_busy, 0);
    if (U_stop) { InterlockedExchange(&U_stop, 0); SetStatusText(TR(L"4K'ya yükseltme durduruldu.")); return; }
    if (U_err[0]) { SetStatusText(TR(L"4K'ya yükseltme yapılamadı.")); Msg(NULL, U_err, MB_ICONWARNING); return; }
    MetaKick(); LibRefresh();
    wchar_t arg[MAX_PATH + 20]; wsprintfW(arg, L"/select,\"%s\"", U_out);
    ExplorerOpen(arg);
    SetStatusText(TR(L"4K video hazır: orijinalin yanına \"(4K)\" adıyla kaydedildi."));
}

// best: 1 = en iyi kalite (Real-ESRGAN x4plus, yavaş), 0 = hızlı (realesr-animevideov3)
void UpsStart(const wchar_t *path, int best) {
    if (U_busy) { Msg(NULL, TR(L"Şu anda başka bir video 4K'ya yükseltiliyor. Bitmesini bekle ya da sağ tık menüsünden durdur."), MB_ICONINFORMATION); return; }
    int w, h, aud; double fps, dur;
    if (!Probe(path, &w, &h, &fps, &dur, &aud)) { Msg(NULL, TR(L"Video okunamadı."), MB_ICONWARNING); return; }
    int sh = w < h ? w : h;
    if (sh >= 2160) { Msg(NULL, TR(L"Bu video zaten 4K ya da daha büyük."), MB_ICONINFORMATION); return; }
    wchar_t exe[MAX_PATH]; BOOL inst = EsrExe(exe);
    wchar_t t[1400];
    int fr = (int)(dur * (fps > 60.5 ? 60 : fps));
    // ölçüm (RTX 4050 dizüstü, 854x480): hızlı ≈ 3,4 kare/sn, en iyi ≈ 0,32 kare/sn; süre görüntü noktası sayısıyla orantılı
    double kps = (best ? 0.32 : 3.4) * (854.0 * 480) / ((double)w * h);
    int mins = (int)(fr / kps / 60 + 1);
    wchar_t est[80];
    if (mins >= 120) swprintf(est, 80, TR(L"yaklaşık %d saat"), (mins + 30) / 60); else swprintf(est, 80, TR(L"yaklaşık %d dakika"), mins);
    swprintf(t, 1400,
        TR(L"%ls  (%dx%d, %d kare)\nTahmini süre: %ls (ekran kartına göre değişir)\n\n"
        L"Yapay zeka (Real-ESRGAN) her kareyi tek tek büyütür ve ayrıntıları tahmin ederek netleştirir. "
        L"Sonuç orijinalin yanına \"(4K)\" adıyla ayrı bir dosya olarak kaydedilir; orijinal değişmez.\n\n"
        L"%ls\n\n"
        L"Bu iş ekran kartını yoğun kullanır ve uzun sürebilir; ilerleme ve kalan süre alttaki durum çubuğunda görünür. "
        L"Oyun ya da ekran kaydı sırasında kendiliğinden bekler.%ls\n\nBaşlatılsın mı?"),
        wcsrchr(path, L'\\') ? wcsrchr(path, L'\\') + 1 : path, w, h, fr, est,
        best ? TR(L"Mod: En iyi kalite. Gerçek çekimlerde en doğal sonucu verir ama çok yavaştır. Kısa videolar için önerilir.")
             : TR(L"Mod: Hızlı. Birkaç kat daha hızlıdır; çizgi film ve oyun görüntülerinde çok iyi, gerçek çekimlerde biraz \"boyanmış\" görünebilir."),
        inst ? L"" : TR(L"\n\nİlk kullanımda yapay zeka modeli bir kez indirilir (yaklaşık 45 MB)."));
    if (Msg(NULL, t, MB_YESNO | MB_ICONQUESTION) != IDYES) return;
    lstrcpynW(U_src, path, MAX_PATH); U_best = best;
    InterlockedExchange(&U_stop, 0); InterlockedExchange(&U_busy, 1);
    HANDLE th = CreateThread(NULL, 0, UpsThread, NULL, 0, NULL);
    if (th) CloseHandle(th); else { InterlockedExchange(&U_busy, 0); SetStatusText(TR(L"4K'ya yükseltme yapılamadı.")); return; }
    SetStatusText(inst ? TR(L"4K'ya yükseltme başlıyor...") : TR(L"Yapay zeka modeli indiriliyor (yalnızca ilk seferde)..."));
}
#ifdef VD_TEST
void UpsTest(const wchar_t *path, int best) {   // onaysız başlat
    if (U_busy) return;
    lstrcpynW(U_src, path, MAX_PATH); U_best = best;
    InterlockedExchange(&U_stop, 0); InterlockedExchange(&U_busy, 1);
    CloseHandle(CreateThread(NULL, 0, UpsThread, NULL, 0, NULL));
}
#endif
