// Yalnızca test derlemesi (-DVD_TEST): İndirilenler\vd_test_cmd.txt dosyasındaki komutları çalıştırır, sonuçları vd_test_log.txt'ye yazar
#include "images.h"
#ifdef VD_TEST
void DlTestAdd(int scope, int fmt, int q, const wchar_t *url);
void RecTestAsk(int ask);
void RecTestAudio(int sys, int mic);
void RecTestKill(void);
void RecTestBuf(int on);
void EdTestLossless(const wchar_t *o);
void EdTestTrim(int i, double in, double out);
void EdTestOvlKey(const wchar_t *path);
void EdTestMlt(const wchar_t *out);
void EdTestKf(int i, int z1, int x1, int y1, int z2, int x2, int y2);
void EdTestClear(void);
void EdTestLoad(const wchar_t *path);
void EdTestAction(const char *action);
void EdTestExport(int codec, int shortSide, int audioOnly, const wchar_t *outPath);
void EdTestSubs(int big, int lang); void EdTestTrk(int ty, int j, int r); void EdTestFx(int j, int fx, int amt); void EdTestKfv(int ty, int j, const char *name, double t, double v); void EdTestEngine(int on); void EdTestEngState(void); void EdTestSeek(double t); void EdTestPlay(void); void EdTestSnap(const wchar_t *out); void EdTestText(const wchar_t *t); void EdTestTrans(int i, int tr);
void LibTestDump(void); void LibTestSort(int v); void LibTestRename(const wchar_t *path, const wchar_t *name); void LibTestMove(const wchar_t *path, int row);
void LibTestFrame(const wchar_t *path);
void LibTestEnter(const wchar_t *path); void LibTestTo(const wchar_t *path, const wchar_t *dir); void LibTestOpen(const wchar_t *path); void LibTestCover(const wchar_t *dir, const wchar_t *video); void DlTestDest(const wchar_t *name);
static wchar_t g_dl[MAX_PATH];
static void TLog(const char *s) {
    if (!g_dl[0]) { wchar_t *d = NULL; if (SUCCEEDED(SHGetKnownFolderPath(&FOLDERID_Downloads, 0, NULL, &d))) { lstrcpynW(g_dl, d, MAX_PATH); CoTaskMemFree(d); } }
    wchar_t p[MAX_PATH]; PathJoin(p, g_dl, L"vd_test_log.txt");
    HANDLE f = CreateFileW(p, FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_ALWAYS, 0, NULL);
    if (f == INVALID_HANDLE_VALUE) return;
    char b[9000]; SYSTEMTIME st; GetLocalTime(&st);
    int n = snprintf(b, sizeof(b), "%02d:%02d:%02d %s\r\n", st.wHour, st.wMinute, st.wSecond, s);
    DWORD wr; WriteFile(f, b, n, &wr, NULL); CloseHandle(f);
}
void LangRestart(void);
static void CALLBACK Poll(HWND h, UINT m, UINT_PTR id, DWORD t) {
    (void)h; (void)m; (void)id; (void)t;
    wchar_t p[MAX_PATH], done[MAX_PATH]; PathJoin(p, g_dl, L"vd_test_cmd.txt"); PathJoin(done, g_dl, L"vd_test_cmd.done");
    HANDLE f = CreateFileW(p, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    if (f == INVALID_HANDLE_VALUE) return;
    char buf[8192]; DWORD rd = 0; ReadFile(f, buf, sizeof(buf) - 1, &rd, NULL); buf[rd] = 0; CloseHandle(f);
    DeleteFileW(done); MoveFileW(p, done);
    char *line = buf;
    while (*line) {
        char *nl = strchr(line, '\n'); if (nl) *nl = 0;
        size_t L = strlen(line); if (L && line[L - 1] == '\r') line[L - 1] = 0;
        char msg[1100]; snprintf(msg, sizeof(msg), "CMD %s", line); TLog(msg);
        int a = 0, b = 0, c = 0; double d1 = 0; char arg[1024] = "";
        if (sscanf(line, "DL %d %d %d %1023[^\n]", &a, &b, &c, arg) == 4) { wchar_t *w = FromUtf8(arg); DlTestAdd(a, b, c, w); free(w); }
        else if (!strcmp(line,"RETRY") && g_njobs==1 && !g_jobs[0]->running && g_jobs[0]->state==3) {
            DlResume(0); TLog("DOWNLOAD retry");
        }
        else if (!strcmp(line,"QUEUEBAD") && !g_njobs) {
            int next=1;
            TLog(!QueueLoad(&next) && !g_njobs ? "QUEUE rejected" : "QUEUE fail");
        }
        else if (!strcmp(line,"QUEUEPAGE") && !g_njobs) {
            const wchar_t *page=L"https://example.invalid/page";
            Job *job=calloc(1,sizeof(*job)); job->caught=1;
            wcscpy(job->url,L"https://example.invalid/temporary.m3u8"); wcscpy(job->page,page);
            g_jobs[g_njobs++]=job;
            int next=10;
            BOOL ok=TRUE;
            for (int i=0;i<2 && ok;i++) {
                ok=QueueSave();
                free(g_jobs[--g_njobs]);
                ok=ok && QueueLoad(&next) && g_njobs==1 && g_jobs[0]->state==3 && g_jobs[0]->errKind==3 &&
                    !g_jobs[0]->caught && !wcscmp(g_jobs[0]->url,page) && !wcscmp(g_jobs[0]->page,page);
            }
            if (g_njobs) DlCancel(0);
            TLog(ok?"QUEUE page restored twice":"QUEUE fail");
        }
        else if (!strcmp(line,"QUEUE") && !g_njobs) {
            const wchar_t *url=L"https://example.invalid/movie?private=queue-secret";
            Job *job=calloc(1,sizeof(*job)); job->quality=4; job->subs=1; job->state=1;
            wcscpy(job->url,url); wcscpy(job->dest,g_dirP); g_jobs[g_njobs++]=job;
            BOOL ok=QueueSave();
            free(job); g_njobs=0;
            int next=20;
            ok=ok && QueueLoad(&next) && g_njobs==1 && g_jobs[0]->state==2 && !g_jobs[0]->running &&
                !wcscmp(g_jobs[0]->url,url) && !wcscmp(g_jobs[0]->dest,g_dirP) && g_jobs[0]->quality==4 && g_jobs[0]->subs==1;
            TLog(ok?"QUEUE restored":"QUEUE fail");
        }
        else if (!strcmp(line,"CLEARQUEUE") && g_njobs==1 && g_jobs[0]->state==2) {
            DlCancel(0); TLog(!g_njobs?"QUEUE cleared":"QUEUE fail");
        }
        else if (sscanf(line,"APPEAR %d",&a)==1 && AppearanceChoose(a)) TLog("APPEAR ok");
        else if (!strncmp(line,"PHOTO ",6)) {
            char *path=strchr(line+6,' ');
            if (path) *path++=0;
            wchar_t *action=FromUtf8(line+6), *p=FromUtf8(path?path:"");
            PhotosTest(action,p); free(action); free(p);
        }
        else if (sscanf(line, "SEC %d", &a) == 1) ShowSectionExt(a);
        else if (sscanf(line, "SETTINGS %d", &a) == 1) { SettingsOpen(a); ShowSectionExt(SEC_SETTINGS); }
        else if (sscanf(line, "LIBTAB %d", &a) == 1) { LibSelectTab(a); TLog("LIBTAB ok"); }
        else if (sscanf(line, "LIBSORT %d", &a) == 1) LibTestSort(a);
        else if (!strcmp(line, "LIBDUMP")) { LibRefresh(); LibTestDump(); }
        else if (sscanf(line, "FRAME %1023[^\n]", arg) == 1) { wchar_t *w = FromUtf8(arg); LibTestFrame(w); free(w); }
        else if (!strncmp(line, "LIBREN ", 7) && strchr(line + 7, '|')) { char *bar = strchr(line + 7, '|'); *bar = 0; wchar_t *p = FromUtf8(line + 7), *n = FromUtf8(bar + 1); LibTestRename(p, n); free(p); free(n); }
        else if (sscanf(line, "LIBMOVE %d %1023[^\n]", &a, arg) == 2) { wchar_t *w = FromUtf8(arg); LibTestMove(w, a); free(w); }
        else if (sscanf(line, "LIBENTER %1023[^\n]", arg) == 1) { wchar_t *w = FromUtf8(arg); LibTestEnter(w); free(w); }
        else if (!strncmp(line, "LIBTO ", 6) && strchr(line + 6, '|')) { char *bar = strchr(line + 6, '|'); *bar = 0; wchar_t *p = FromUtf8(line + 6), *d = FromUtf8(bar + 1); LibTestTo(p, d); free(p); free(d); }
        else if (sscanf(line, "PASTE %1023[^\n]", arg) == 1) { wchar_t *w = FromUtf8(arg); SetClipboardTextW(w); free(w); SendMessageW(g_hwnd, WM_COMMAND, 500, 0); TLog("PASTE ok"); }   // "Bağlantıyı yapıştır" düğmesi
        else if (!strncmp(line, "COVER ", 6) && strchr(line + 6, '|')) { char *bar = strchr(line + 6, '|'); *bar = 0; wchar_t *d = FromUtf8(line + 6), *v = FromUtf8(bar + 1); LibTestCover(d, v); free(d); free(v); }
        else if (!strncmp(line, "THUMB ", 6) && strchr(line + 6, '|')) { char *bar = strchr(line + 6, '|'); *bar = 0; wchar_t *v = FromUtf8(line + 6); BOOL ok = MetaSetThumb(v, NULL, atof(bar + 1)) && MetaHasCustomThumb(v); free(v); TLog(ok ? "THUMB ok" : "THUMB fail"); }
        else if (!strncmp(line, "DLDEST", 6)) { wchar_t *w = FromUtf8(line[6] == ' ' ? line + 7 : ""); DlTestDest(w); free(w); TLog("DLDEST ok"); }
        else if (!strcmp(line, "PSUBS")) { HWND pw = FindWindowW(L"VDPlayerTest", NULL); if (pw) PostMessageW(pw, WM_APP + 79, 0, 0); else TLog("PLAYER yok"); }
        else if (sscanf(line, "LIBOPEN %1023[^\n]", arg) == 1) { wchar_t *w = FromUtf8(arg); LibTestOpen(w); free(w); }
        else if (sscanf(line, "PLIB %d", &a) == 1) { HWND pw = FindWindowW(L"VDPlayerTest", NULL); if (pw) PostMessageW(pw, WM_APP + 84, a, 0); else TLog("PLAYER yok"); }
        else if (!strcmp(line, "PPLUS")) { HWND pw = FindWindowW(L"VDPlayerTest", NULL); if (pw) PostMessageW(pw, WM_APP + 82, 0, 0); else TLog("PLAYER yok"); }
        else if (!strcmp(line, "PTABS")) { HWND pw = FindWindowW(L"VDPlayerTest", NULL); if (pw) PostMessageW(pw, WM_APP + 80, 0, 0); else TLog("PLAYER yok"); }
        else if (sscanf(line, "PRELEASE %1023[^\n]", arg) == 1) { wchar_t *w = FromUtf8(arg); PlayerRelease(w); TLog(PlayerUses(w) ? "PRELEASE fail" : "PRELEASE ok"); free(w); }
        else if (!strcmp(line, "REC")) SendMessageW(g_hwnd, WM_HOTKEY, 1, 0);
        else if (sscanf(line, "RECASK %d", &a) == 1) RecTestAsk(a);
        else if (sscanf(line, "AUDIO %d %d", &a, &b) == 2) RecTestAudio(a, b);
        else if (!strcmp(line, "RECKILL")) RecTestKill();
        else if (sscanf(line, "BUF %d", &a) == 1) RecTestBuf(a);
        else if (!strcmp(line, "CODECS")) { char t[120]; snprintf(t, sizeof t, "SysCodec AV1=%d HEVC=%d Opus=%d DlCompat=%d", SysCodec(1), SysCodec(2), SysCodec(3), DlCompat()); TLog(t); }
        else if (sscanf(line, "EDADD %1023[^\n]", arg) == 1) { wchar_t *w = FromUtf8(arg); EdAddFile(w); free(w); }
        else if (sscanf(line, "EDSUB %d %d", &a, &b) == 2) EdTestSubs(a, b);
        else if (sscanf(line, "EDLOSS %1023[^\n]", arg) == 1) { wchar_t *w = FromUtf8(arg); EdTestLossless(w); free(w); }
        else if (sscanf(line, "EDACTION %31s", arg) == 1) EdTestAction(arg);
        else if (!strcmp(line, "EDCLEAR")) EdTestClear();
        else if (sscanf(line, "ENG %d", &a) == 1) EdTestEngine(a);
        else if (!strncmp(line, "ENGSTATE", 8)) EdTestEngState();
        else if (sscanf(line, "EDTXT %1023[^\n]", arg) == 1) { wchar_t *w = FromUtf8(arg); EdTestText(w); free(w); }
        else if (sscanf(line, "EDTRANS %d %d", &a, &b) == 2) EdTestTrans(a, b);
        else if (sscanf(line, "EDTRK %d %d %d", &a, &b, &c) == 3) EdTestTrk(a, b, c);
        else if (sscanf(line, "EDFX %d %d %d", &a, &b, &c) == 3) EdTestFx(a, b, c);
        else if (!strncmp(line, "EDKFV ", 6)) { char nm[32] = ""; double t = 0, v = 0; if (sscanf(line + 6, "%d %d %31s %lf %lf", &a, &b, nm, &t, &v) == 5) EdTestKfv(a, b, nm, t, v); }
        else if (sscanf(line, "UPS %d %1023[^\n]", &a, arg) == 2) { wchar_t *w = FromUtf8(arg); UpsTest(w, a); free(w); }
        else if (!strcmp(line, "UPSSTOP")) UpsCancel();
        else if (sscanf(line, "OPENP %1023[^\n]", arg) == 1 || sscanf(line, "OPENT %1023[^\n]", arg) == 1) { wchar_t *w = FromUtf8(arg); static PItem it; lstrcpynW(it.path, w, MAX_PATH); { const wchar_t *bs = wcsrchr(w, L'\\'); lstrcpynW(it.name, bs ? bs + 1 : w, MAX_PATH); }; OpenPlayer(&it, 1, 0, it.name, line[4] == 'T'); free(w); }
        else if (sscanf(line, "SEEK %lf", &d1) == 1) EdTestSeek(d1);
        else if (!strncmp(line, "PLAY", 4)) EdTestPlay();
        else if (sscanf(line, "SNAP %1023[^\n]", arg) == 1) { wchar_t *w = FromUtf8(arg); EdTestSnap(w); free(w); }
        else if (sscanf(line, "EDMLT %1023[^\n]", arg) == 1) { wchar_t *w = FromUtf8(arg); EdTestMlt(w); free(w); }
        else if (sscanf(line, "PRO %1023[^\n]", arg) == 1) { wchar_t *w = FromUtf8(arg); ProOpen(w); free(w); }
        else if (sscanf(line, "EDOVLKEY %1023[^\n]", arg) == 1) { wchar_t *w = FromUtf8(arg); EdTestOvlKey(w); free(w); }
        else if (!strncmp(line, "EDKF ", 5)) { int v[7] = { 0 }; sscanf(line + 5, "%d %d %d %d %d %d %d", &v[0], &v[1], &v[2], &v[3], &v[4], &v[5], &v[6]); EdTestKf(v[0], v[1], v[2], v[3], v[4], v[5], v[6]); }
        else if (!strncmp(line, "EDTRIM ", 7)) { int i = 0; double x = 0, y = 0; sscanf(line + 7, "%d %lf %lf", &i, &x, &y); EdTestTrim(i, x, y); }
        else if (!strcmp(line, "REPLAY")) SendMessageW(g_hwnd, WM_HOTKEY, 3, 0);
        else if (sscanf(line, "SET %63s %d", arg, &a) == 2) { wchar_t *w = FromUtf8(arg); SaveSettingInt(w, a); free(w); }
        else if (!strcmp(line, "PAUSE")) SendMessageW(g_hwnd, WM_HOTKEY, 2, 0);
        else if (sscanf(line, "EDLOAD %1023[^\n]", arg) == 1) { wchar_t *w = FromUtf8(arg); EdTestLoad(w); free(w); }
        else if (sscanf(line, "EDEXP %d %d %d %1023[^\n]", &a, &b, &c, arg) == 4) { wchar_t *w = FromUtf8(arg); EdTestExport(a, b, c, w); free(w); }
        else if (!strcmp(line, "QUIT")) PostMessageW(g_hwnd, WM_CLOSE, 0, 0);
        else if (sscanf(line, "LANG %15s", arg) == 1) {   // LANG de: dili değiştir ve programı yeniden başlat
            wchar_t *w = FromUtf8(arg); int k = -1;
            for (int i = 0; i < LangCount(); i++) if (!lstrcmpiW(LangCode(i), w)) k = i;
            free(w);
            if (k >= 0) { LangSet(k); TLog("LANG yeniden baslatiliyor"); LangRestart(); } else TLog("LANG bilinmeyen kod");
        }
        else if (!strcmp(line, "CRASH")) HataTestCokme();
        else if (sscanf(line, "HANG %d", &a) == 1) Sleep((DWORD)a * 1000);   // ana iş parçacığını kilitle (donma raporu denemesi)
        else if (!strcmp(line, "HATATEST")) HataTestGonder();
        else if (!strcmp(line, "SAC")) { char t[80]; snprintf(t, sizeof t, "SAC engel=%d/%d/%d", SacEngel(4551, 0), SacEngel(0, 0xC0E90002u), SacEngel(5, 1)); TLog(t); SacKontrol(0, 0xC0E90002u); }
        else if (!strcmp(line, "ERRMODE")) { char t[60]; UINT m = GetErrorMode(); snprintf(t, sizeof t, "ErrorMode=0x%X", m); TLog(t); }
        else if (!strcmp(line, "HATALIST")) HataTestListe();
        else if (!strcmp(line, "HATAPEND")) HataTestBekleyen();
        else if (sscanf(line, "HATADSN %1023s", arg) == 1) { wchar_t *w = FromUtf8(arg); HataTestDsn(w); free(w); TLog("HATADSN ayarlandi"); }
        else if (sscanf(line, "UPDBASE %1023[^\n]", arg) == 1) { wchar_t *w = FromUtf8(arg); UpdTestBase(w); free(w); }
        else if (!strcmp(line, "UPDCHECK")) UpdCheck(TRUE);
        else if (!strcmp(line, "UPDRESTART")) UpdTestRestart();
        else if (sscanf(line, "SHARE %1023[^\n]", arg) == 1) { wchar_t *w = FromUtf8(arg); ShrinkAdd(w, 3); free(w); }
        else if (sscanf(line, "SHRINK %1023[^\n]", arg) == 1) { wchar_t *w = FromUtf8(arg); ShrinkAdd(w, 1); free(w); }
        else if (sscanf(line, "LOGIN %1023[^\n]", arg) == 1) { wchar_t *w = FromUtf8(arg); int n = LoginWindow(w); free(w); char b[64]; snprintf(b, 64, "LOGIN sonuc %d", n); TLog(b); }
        else if (!strncmp(line, "FF ", 3)) {   // ffmpeg ölçüm komutu: çıktı vd_test_ff.txt dosyasına eklenir
            wchar_t *a = FromUtf8(line + 3), cmd[4096], out[MAX_PATH];
            wsprintfW(cmd, L"cmd /c \"\"%s\\ffmpeg.exe\" -hide_banner %s >> \"%s\\vd_test_ff.txt\" 2>&1\"", g_tools, a, g_dl);
            (void)out;
            RunHidden(cmd, g_tools, 120000);
            free(a); TLog("FF bitti");
        }
        if (!nl) break;
        line = nl + 1;
    }
}
void TestInit(void) {
    wchar_t *up = NULL;
    if (SUCCEEDED(SHGetKnownFolderPath(&FOLDERID_Downloads, 0, NULL, &up))) { lstrcpynW(g_dl, up, MAX_PATH); CoTaskMemFree(up); }
    TLog("test derlemesi başladı");
    SetTimer(NULL, 0, 1500, Poll);
}
void TestLog(const char *s) { TLog(s); }
#else
void TestInit(void) {}
void TestLog(const char *s) { (void)s; }
#endif
