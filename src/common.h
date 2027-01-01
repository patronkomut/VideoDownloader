// VideoDownloader - ortak tanımlar
#pragma once
#define UNICODE
#define _UNICODE
#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <windowsx.h>
#include <shlobj.h>
#include <shellapi.h>
#include <dwmapi.h>
#include <wchar.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "mpv/client.h"

#define APP_VERSION L"6.7.2"
#define APP_NAME    L"VideoDownloader"

// ---------- renkler ----------
typedef struct { COLORREF bg, head, panel, panel2, hover, row, sep, edit, white, gray, dis, red, red_d, green, green_d, selbg; } Palette;
extern const Palette *g_palette;
void ThemeInit(void);
int ThemeNow(void);
const wchar_t *ThemeName(int i);
void DarkMenus(void);          // açılır menüler koyu
void DarkScroll(HWND h);       // kaydırma çubuğu koyu
BOOL AppearanceChoose(int id);
BOOL ToolbarVisible(int i);
#define C_BG (g_palette->bg)
#define C_HEAD (g_palette->head)
#define C_PANEL (g_palette->panel)
#define C_PANEL2 (g_palette->panel2)
#define C_HOVER (g_palette->hover)
#define C_ROW (g_palette->row)
#define C_SEP (g_palette->sep)
#define C_EDIT (g_palette->edit)
#define C_WHITE (g_palette->white)
#define C_GRAY (g_palette->gray)
#define C_DIS (g_palette->dis)
#define C_RED (g_palette->red)
#define C_RED_D (g_palette->red_d)
#define C_GREEN (g_palette->green)
#define C_GREEN_D (g_palette->green_d)
#define C_SELBG (g_palette->selbg)
#define C_BLACK   RGB(0, 0, 0)
#define C_BLUE    RGB(59, 130, 246)

// ---------- mesajlar ----------
#define WM_APP_READY   (WM_APP + 1)
#define WM_APP_JOB     (WM_APP + 2)
#define WM_APP_META    (WM_APP + 3)
#define WM_APP_OFFLINE (WM_APP + 4)
#define WM_MPV         (WM_APP + 20)

// ---------- global durum (main.c) ----------
extern HWND g_hwnd;
extern HFONT g_fTitle, g_fBig, g_fNorm, g_fSmall, g_fTiny, g_fIcon, g_fIconBig, g_fSemi;
extern HBRUSH g_brBg, g_brPanel, g_brWhite, g_brRow, g_brEdit;
void DrawGlyph(HDC dc, RECT *r, wchar_t glyph, COLORREF c, HFONT f);
int BtnFitWidth(HWND b);
void AddTip(HWND ctl, const wchar_t *text);
extern double g_scale;
extern wchar_t g_tools[MAX_PATH], g_root[MAX_PATH], g_dirV[MAX_PATH], g_dirA[MAX_PATH], g_dirP[MAX_PATH],
               g_dirE[MAX_PATH], g_dirR[MAX_PATH], g_meta[MAX_PATH], g_ini[MAX_PATH];
extern volatile BOOL g_ready, g_updating;
static inline int S(int v) { return (int)(v * g_scale + 0.5); }

// ---------- ana pencere / ayarlar (main.c) ----------
void SetStatusText(const wchar_t *t);
// ---- dil desteği (lang.c) ----
const wchar_t *TR(const wchar_t *tr);      // Türkçe kaynak metnin seçili dildeki karşılığı (yoksa kendisi)
void LangInit(void);                      // ayarlardan ya da Windows dilinden dili seçer (g_ini hazır olmalı)
int LangCount(void);
const wchar_t *LangCode(int i);           // "tr", "en", ...
const wchar_t *LangNative(int i);         // "Türkçe", "English", ...
int LangCur(void);
const wchar_t *LangLocale(void);          // "tr-TR", "en-US", ...
const wchar_t *LangFont(void);            // dile uygun arayüz yazı tipi (NULL: varsayılan)
wchar_t LangDec(void);                    // ondalık ayırıcı
BOOL LangIsTr(void);
BOOL LangIsRtl(void);
// Arapça seçiliyken Arapça harf içeren metinler sağdan sola okuma sırasıyla çizilir (sayılar ve "MB" yerinde kalır)
int VdDrawText(HDC dc, LPCWSTR s, int n, LPRECT r, UINT f);
#define DrawTextW(a, b, c, d, e) VdDrawText(a, b, c, d, e)
void LangSet(int i);
int GetSettingInt(const wchar_t *key, int def);
int SysCodec(int what);   // 1 AV1, 2 HEVC, 3 Opus: Windows oynatıcısı açabiliyor mu
int DlCompat(void);       // indirmeler H.264/AAC olarak mı alınmalı
void SaveSettingInt(const wchar_t *key, int v);
void SaveSetting(const wchar_t *key, const wchar_t *v);
void ApplySettings(void);

// ---------- yardımcılar (util.c) ----------
char *ReadTextFile(const wchar_t *path, DWORD limit);
BOOL WriteBytes(HANDLE f, const void *data, DWORD size);
BOOL CommitFile(HANDLE f, const wchar_t *tmp, const wchar_t *path, BOOL ok);
BOOL FileExists(const wchar_t *p);
BOOL DirExists(const wchar_t *p);
void PathJoin(wchar_t *out, const wchar_t *a, const wchar_t *b);
int Msg(HWND owner, const wchar_t *text, UINT flags);
char *ToUtf8(const wchar_t *w);
wchar_t *FromUtf8(const char *s);
BOOL StartPiped(wchar_t *cmd, DWORD flags, const wchar_t *cwd, const STARTUPINFOW *si, PROCESS_INFORMATION *pi);
BOOL StartTask(const wchar_t *cmd, const wchar_t *cwd, DWORD priority, HANDLE *readEnd,
               HANDLE *job, PROCESS_INFORMATION *pi, HANDLE *slot, volatile LONG *stop);
void TrackTask(HANDLE *slot, HANDLE handle, volatile LONG *stop, BOOL job);
void StopTask(HANDLE *slot, volatile LONG *stop, BOOL job);
void ReleaseTask(HANDLE *slot);
DWORD RunHidden(wchar_t *cmd, const wchar_t *cwd, DWORD timeoutMs);
BOOL UrlOk(const wchar_t *u);
void WinExe(wchar_t *out, const wchar_t *rel);
BOOL ShellUnzip(const wchar_t *zip, const wchar_t *dir);
void ExplorerOpen(const wchar_t *args);
void VdBackgroundThread(DWORD childPrio);
char *RunCapture(wchar_t *cmd, const wchar_t *cwd, DWORD timeoutMs);
char *RunDiagnostics(wchar_t *cmd, const wchar_t *cwd, DWORD timeoutMs);
BOOL Online(void);
void FillRound(HDC dc, RECT *r, COLORREF c, int rad);
void FillRectC(HDC dc, RECT *r, COLORREF c);
void TextAt(HDC dc, int x, int y, const wchar_t *t, HFONT f, COLORREF c);
void DrawLogo(HDC dc, int x, int y, int sz);
void FmtTime(double t, wchar_t *out);
void FmtSize(ULONGLONG b, wchar_t *out);
void DrawButton(DRAWITEMSTRUCT *d);
HWND Btn(HWND p, const wchar_t *t, int id, int x, int y, int w, int h);
BOOL AskText(HWND owner, const wchar_t *prompt, const wchar_t *def, wchar_t *out, int cap);
BOOL AskName(HWND owner, const wchar_t *prompt, const wchar_t *def, wchar_t *out);
void SanitizeName(wchar_t *s);
BOOL ChooseFolder(HWND owner, const wchar_t *title, wchar_t *out);
void SetClipboardTextW(const wchar_t *t);
BOOL IsVideoExt(const wchar_t *n);
BOOL IsAudioExt(const wchar_t *n);
const wchar_t *MenuEsc(const wchar_t *s);   // menüde "&" harfi görünsün (yalnızca arayüz iş parçacığı)
void MenuUnesc(wchar_t *s);
BOOL RotatedQuarter(const char *probe);     // ffprobe çıktısı: video 90/270 derece döndürülerek gösteriliyor mu
BOOL IsMediaExt(const wchar_t *n);

// ---------- meta veritabanı (meta.c) ----------
typedef struct {
    wchar_t path[MAX_PATH];
    ULONGLONG size, mtime, added;
    double dur, fps;
    int w, h, id, probed;        // probed: 0 bekliyor, 1 tamam, -1 başarısız
    wchar_t vcodec[24];
    wchar_t url[512];
    wchar_t channel[128];
    int order;                   // oynatma listesindeki sıra (0: bilinmiyor)
    HBITMAP hbm;                 // bellek içi küçük resim
} Meta;
void MetaInit(void);
void MetaInitReadOnly(void);   // oynatıcı süreci: bilgileri ana program yazar, burada yalnızca okunur
BOOL MetaReload(void);          // ana program dosyayı değiştirdiyse yeniden oku
Meta *MetaGet(const wchar_t *path, BOOL create);   // kilit tutulmadan çağrılabilir; dönen işaretçi kısa süre geçerli
void MetaLock(void);
void MetaUnlock(void);
void MetaMoved(const wchar_t *from, const wchar_t *to);
void MetaSetSource(const wchar_t *path, const wchar_t *url, const wchar_t *channel);
void MetaSetOrder(const wchar_t *path, int order);
// 4K Video Downloader+ kitaplığı (k4.c)
int ExtRootCount(void);
const wchar_t *ExtRoot(int i);
BOOL ExtPlaylistTitle(const wchar_t *dir, wchar_t *out, int cap);
BOOL IsExtPath(const wchar_t *path);
void ExtInitFast(void);
void ExtImportAsync(void);
void ExtOnMessage(WPARAM w, LPARAM l);
void TestInit(void);
void TestLog(const char *s);
void MetaSaveSoon(void);
void MetaSaveNow(void);
void MetaKick(void);
HBITMAP MetaThumb(Meta *m);
int MetaImportNew(const wchar_t *tsvPath);
BOOL MetaMakeThumb(const wchar_t *src, double at, const wchar_t *out);
BOOL MetaSetThumb(const wchar_t *path, const wchar_t *image, double at);
BOOL MetaHasCustomThumb(const wchar_t *path);
BOOL MetaResetThumb(const wchar_t *path);
BOOL MetaThumbFile(const wchar_t *path, wchar_t *out);

// ---------- oynatıcı (player.c) ----------
typedef struct { wchar_t path[MAX_PATH]; wchar_t name[MAX_PATH]; } PItem;
void OpenPlayer(PItem *items, int n, int start, const wchar_t *title, BOOL newTab);   // newTab: açık videoya dokunma, yanına yeni sekme aç
BOOL PlayerIsOpen(void);
void PlayerPlayHere(PItem *items, int n, int start, const wchar_t *title);   // oynatıcıdaki kitaplık sekmesinde seçileni o sekmede oynat
void PlayerPickHere(void);   // aynı sekmede oynatmak için bilgisayardan dosya seçtir
BOOL PlayerUses(const wchar_t *path);
BOOL PlayerInFront(void);                  // kullanıcı şu anda oynatıcıda
void PlayerClose(void);                    // oynatıcıyı kapatır, kapanmasını kısa süre bekler
void PlayerRelease(const wchar_t *path);   // dosyayı/klasörü kullanan sekmeleri kapatır
BOOL PlayerHandleKey(MSG *msg);
int PlayerProcessMain(const wchar_t *listFile);
void PlayerOpenListFile(const wchar_t *file);

// ---------- kitaplık (library.c) ----------
void LibCreate(HWND h);
void LibLayout(int w, int h);
void LibPaint(HDC dc, int w, int h);
BOOL LibCommand(int id, int code, HWND ctl);
BOOL LibDrawItem(DRAWITEMSTRUCT *d);
BOOL LibMeasure(MEASUREITEMSTRUCT *m);
void LibRefresh(void);
void LibShow(BOOL show);
HWND LibPageCreate(HWND parent);   // oynatıcı sürecinde: kitaplığı oynatıcının içine kur
typedef struct {                   // bir kitaplık sekmesinin görünümü (sıfırlanmış hali: baştan başla)
    int tab, inPl, top;
    wchar_t plPath[MAX_PATH], plName[MAX_PATH], search[256];
} LibView;
void LibPageSave(LibView *v);      // sekme arkaya gidiyor: görünümünü sakla
void LibPageOpen(const LibView *v);   // sekme öne geldi: görünümünü kur, listeyi yenile ve odağı ver
BOOL LibHandleKey(MSG *msg);
void LibOnMeta(void);
void LibInvalidate(void);

// ---------- indirme (download.c) ----------
typedef struct Job {
    int state;                 // 0 bekliyor, 1 iniyor, 2 duraklatıldı, 3 hata, 4 bitti
    int audio, playlist, quality, subs;
    wchar_t url[2048];
    wchar_t title[MAX_PATH];
    wchar_t info[256];
    wchar_t err[300];
    int pct;
    HANDLE job;
    volatile BOOL stop;
    int id, running;           // eşzamanlı indirmeler için
    int imp, ck, errKind, sb, sac;  // imp: tarayıcı gibi bağlan, ck: tarayıcı oturumu (1 Firefox, 2 Edge, 3 Chrome), errKind: 1 engel, 2 giriş, 3 tanınmadı
    wchar_t dest[MAX_PATH];    // boş değilse doğrudan bu oynatma listesi klasörüne indirilir
    int caught, subWarn;       // caught: program içi tarayıcıda yakalanan akış; subWarn: altyazı alınamadı
    wchar_t referer[1024], ua[300], name[MAX_PATH], subErr[200], page[2048];
} Job;
extern Job *g_jobs[64];
extern int g_njobs;
BOOL OrdCommit(void);
void OrdReload(void);
int OrdGet(const wchar_t *view, const wchar_t *path);
void OrdSet(const wchar_t *view, const wchar_t *path, int order);
void OrdRename(const wchar_t *from, const wchar_t *to);
BOOL QueueLoad(int *next);
BOOL QueueSave(void);
void DlInit(void);
void DlPasteAndGo(void);
void DlAddUrl(const wchar_t *url);
void DlPause(int i);
void DlResume(int i);
void DlCancel(int i);
void DlOnMessage(WPARAM w, LPARAM l);
void DlCreateToolbar(HWND h);
void DlLayout(int w);
void DlShow(BOOL show);
BOOL DlCommand(int id);
void DlStopAll(void);
enum { DO_PARALLEL, DO_COMPAT, DO_SHRINK, DO_SPONSOR, DO_SESSION, DO_HASLOGIN };
int DlOption(int what);
void DlOptionSet(int what, int v);
void DlSiteLogin(void);
void DlLoadCookies(void);
void DlForgetLogins(void);
void DlPasteTo(const wchar_t *dir);
void DlCheckDestination(void);
void DlViewChanged(void);               // kitaplıkta bir listeye girilince ya da çıkılınca
BOOL LibOpenPlaylist(wchar_t *out);     // ana pencerede şu an içi görüntülenen oynatma listesinin klasörü
void DlPlaylistRenamed(const wchar_t *from, const wchar_t *to);
int CatchWindow(const wchar_t *startUrl, wchar_t *media, int mediaCap, wchar_t *title, wchar_t *ua, wchar_t *page);

// ---------- ekran kaydı (recorder.c) ----------
void RecCreate(HWND h);
void RecLayout(int w, int h);
void RecPaint(HDC dc, int w, int h);
void RecShow(BOOL show);
BOOL RecCommand(int id);
enum { RO_H264, RO_SHRINK, RO_REPLAY, RO_ASK, RO_MINIMIZE };
int RecOption(int what);
void RecOptionSet(int what, int v);
void RecOnHotkey(int id);
void RecOnTimer(void);
BOOL RecBusy(void);
BOOL RecFinalizing(void);
BOOL RecStopForExit(void);
void RecBufTick(void);
void LibSelectTab(int t);
void ShowSectionExt(int s);

// ---------- paylaşılan mpv (player.c) ----------
mpv_handle *MpvCreateEmbedded(HWND wid, BOOL audioOnly);
void MpvCmdH(mpv_handle *h, const char *a0, const char *a1, const char *a2, const char *a3, const char *a4);
void MpvSetH(mpv_handle *h, const char *prop, const char *val);
void MpvObserveH(mpv_handle *h, uint64_t id, const char *name, mpv_format f);
mpv_event *MpvWaitH(mpv_handle *h);
void MpvWakeupH(mpv_handle *h, void (*cb)(void *), void *d);
void MpvDestroyH(mpv_handle *h);
void MpvCmdArrH(mpv_handle *h, const char **args);
BOOL MpvHookAddH(mpv_handle *h, uint64_t id, const char *name);
void MpvHookContinueH(mpv_handle *h, uint64_t id);
BOOL MpvGetIntH(mpv_handle *h, const char *prop, int64_t *v);

// ---------- editör (editor.c) ----------
void EdCreate(HWND h);
void EdLayout(int w, int h);
void EdPaint(HDC dc, int w, int h);
void EdShow(BOOL show);
BOOL EdCommand(int id, int code, HWND ctl);
void EdOnTimer(void);
void EdShutdown(void);
void EdOnEditKill(HWND e);
BOOL EdHandleKey(MSG *msg);
void EdAddFile(const wchar_t *path);
void EdOnMpv(void);
void EdOnExport(WPARAM w, LPARAM l);
BOOL EdBusy(void);
#define WM_ED_MPV    (WM_APP + 30)
#define WM_ED_EXPORT (WM_APP + 31)
#define WM_APP_SHRINK (WM_APP + 40)
#define WM_APP_EXTROOT (WM_APP + 41)
#define WM_APP_LIBDIRTY (WM_APP + 42)
#define WM_APP_PRO (WM_APP + 43)
void ProOpen(const wchar_t *file);   // profesyonel editör (Shotcut); ilk kullanımda indirir
void ProOnMsg(WPARAM w, LPARAM l);
BOOL ProInstalled(wchar_t *exe);
void ProInstallEngine(void);          // motoru (Shotcut klasörü) Shotcut'ı açmadan indir
#define WM_ENG_FRAME (WM_APP + 44)
#define WM_APP_UPS (WM_APP + 45)
#define WM_APP_SUB (WM_APP + 46)
#define WM_YT_REQUEST (WM_APP + 51)
#define WM_YT_RESULT (WM_APP + 52)
#define WM_UPD_CONSENT (WM_APP + 50)
#define TIMER_UPDATE 13
enum { UPD_NO, UPD_YES, UPD_DEFER };
int UpdConsent(BOOL manual);
void UpdSchedule(void);
#define WM_APP_UPD (WM_APP + 47)
#define WM_APP_HATA (WM_APP + 48)
// hata.c: çökme/donma/hata raporları
void HataInit(int surec);              // 0 ana program, 1 oynatıcı, 2 rapor süreci
void HataYenidenKur(void);             // DLL yükledikten sonra çökme yakalayıcıyı yeniden kur
void HataIzle(HWND h);                 // ana pencere için donma izleyicisi
void HataBildir(const wchar_t *mesaj, const wchar_t *ayrinti);
void HataOnMsg(WPARAM w, LPARAM l);
BOOL SacEngel(DWORD hata, DWORD cikis);   // Windows Akıllı Uygulama Denetimi engeli mi
void SacKontrol(DWORD hata, DWORD cikis);  // engelse kullanıcıya bir kez açıklar (her iş parçacığından)
void SacGoster(void);
void HataOnPending(int n);
int HataRaporuMain(const wchar_t *base);
void HataBekleyenler(void);
void HataKlasorAc(void);
const wchar_t *HataKlasor(void);
const wchar_t *StatusTextNow(void);
#ifdef VD_TEST
void HataTestCokme(void);
void HataTestGonder(void);
void HataTestDsn(const wchar_t *d);
void HataTestListe(void);
void HataTestBekleyen(void);
#endif
BOOL Sha256File(const wchar_t *p, char out[65]);
BOOL UpdAvailable(void);
void UpdCheck(BOOL manual);
void UpdOnMsg(WPARAM w, LPARAM l);
int UpdVersion(void);                  // bu programın sürümü (60502 gibi)
void UpdWaitOld(const wchar_t *mutexName);
BOOL UpdSwitchPending(void);
void UpdAfterStart(const wchar_t *oldExe);
BOOL UpdOwnPayload(const wchar_t *self, long long *off, long long *len);
BOOL UpdFetchPayload(const wchar_t *zipOut, wchar_t *err, int errCap);
#define PAKET_BOYUT 146656595LL   // GitHub'daki araç paketinin boyu (guncelleme/paket.txt); araç klasörünün adı bundan gelir
#ifdef VD_TEST
void UpdTestBase(const wchar_t *b);
void UpdTestRestart(void);
#endif
void EdSubOnMsg(WPARAM w, LPARAM l);
void ColorFixAsync(void); int DlActiveCount(void); BOOL DenoPath(wchar_t *out); void DenoEnsure(void);
// yapay zeka ile 4K (upscale.c)
BOOL UpsBusy(void);
void UpsCancel(void);
void UpsStart(const wchar_t *path, int best);
void UpsOnMsg(WPARAM w, LPARAM l);
void UpsTest(const wchar_t *path, int best);
BOOL EngAvailable(void); BOOL EngInit(void); const wchar_t *EngError(void); const wchar_t *EngRoot(void);
BOOL EngLoad(const wchar_t *mltFile, HWND wnd, int pw, int ph, int startFrame); void EngClose(void); BOOL EngLoaded(void);
double EngFps(void); int EngLength(void); void EngSeek(double sec); void EngPlay(BOOL play); double EngPos(void); void EngVolume(double v);
void EngPaint(HDC dc, RECT *r); int EngShownFrame(void); BOOL EngSaveFrame(const wchar_t *png);
void LibWatchStart(void);
void GuideCreate(HWND parent);
void GuideLayout(int w, int h);
void GuideShow(BOOL show);
// ---------- ayarlar sayfası (settings.c) ----------
#define SEC_SETTINGS 5
enum { SET_GENERAL, SET_DOWNLOAD, SET_SITES, SET_RECORD, SET_ABOUT };
void SettingsCreate(HWND parent);
void SettingsLayout(int w, int h);
void SettingsShow(BOOL show);
void SettingsRefresh(void);
void SettingsOpen(int section);
void LangChoose(int i);
int SectionNow(void);
void DrawSwitch(HDC dc, RECT *r, BOOL on, BOOL disabled);
void LibOnDirty(void);
BOOL LibIsDirty(void);
// ---------- küçültme kuyruğu (shrink.c) ----------
void ShrinkInit(void);
void ShrinkAdd(const wchar_t *path, int mode);   // mode: 0 elle, 1 indirme sonrası, 2 kayıt sonrası
BOOL ShrinkBusy(void);
void ShrinkStopForExit(void);
void ShrinkOnMsg(WPARAM w, LPARAM l);
void ShrinkMoved(const wchar_t *from, const wchar_t *to);   // sıradaki dosya (ya da klasörü) taşındı
void MetaReprobe(const wchar_t *path);
// ---------- program içi giriş (login.c) ----------
void SessionInit(void);
BOOL SessionImport(const wchar_t *source);
BOOL SessionTemp(wchar_t *result);
BOOL SessionForget(void);
void LoginPaths(wchar_t *dataDir, wchar_t *cookieFile);
int LoginWindow(const wchar_t *startUrl);
void DlResume(int i);
