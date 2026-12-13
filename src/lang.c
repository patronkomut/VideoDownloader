// VideoDownloader - dil desteği. Kaynakta metinler Türkçe yazılır ve TR(L"...") ile sarılır;
// seçili dil Türkçe değilse lang_data.h'deki tablodan karşılığı döndürülür (yoksa Türkçe metin kalır).
#include "common.h"
#include "lang_data.h"   // araclar/dil_uret.py üretir: LD_N, LD_SRC[], LD_TAB[]

typedef struct { const wchar_t *code, *native, *locale, *font; wchar_t dec; WORD prim; } LangInfo;
static const LangInfo LI[] = {
    { L"tr", L"Türkçe",      L"tr-TR", NULL,                  L',', LANG_TURKISH },
    { L"en", L"English",     L"en-US", NULL,                  L'.', LANG_ENGLISH },
    { L"de", L"Deutsch",     L"de-DE", NULL,                  L',', LANG_GERMAN },
    { L"fr", L"Français",    L"fr-FR", NULL,                  L',', LANG_FRENCH },
    { L"es", L"Español",     L"es-ES", NULL,                  L',', LANG_SPANISH },
    { L"pt", L"Português",   L"pt-BR", NULL,                  L',', LANG_PORTUGUESE },
    { L"it", L"Italiano",    L"it-IT", NULL,                  L',', LANG_ITALIAN },
    { L"nl", L"Nederlands",  L"nl-NL", NULL,                  L',', LANG_DUTCH },
    { L"ru", L"Русский",     L"ru-RU", NULL,                  L',', LANG_RUSSIAN },
    { L"ar", L"العربية",     L"ar-SA", L"Segoe UI",           L'.', LANG_ARABIC },
    { L"hi", L"हिन्दी",        L"hi-IN", L"Nirmala UI",         L'.', LANG_HINDI },
    { L"zh", L"中文(简体)",   L"zh-CN", L"Microsoft YaHei UI", L'.', LANG_CHINESE },
    { L"ja", L"日本語",       L"ja-JP", L"Yu Gothic UI",       L'.', LANG_JAPANESE },
    { L"ko", L"한국어",       L"ko-KR", L"Malgun Gothic",      L'.', LANG_KOREAN },
};
#define NLANG ((int)(sizeof LI / sizeof LI[0]))
static int L_cur = 0;
static const wchar_t *const *L_tab = NULL;
#define HSIZE 4096
static short L_hash[HSIZE];   // LD_SRC indeksi + 1 (0 = boş)

static unsigned HashW(const wchar_t *s) { unsigned h = 2166136261u; while (*s) { h ^= (unsigned)*s++; h *= 16777619u; } return h; }

int LangCount(void) { return NLANG; }
const wchar_t *LangCode(int i) { return (i >= 0 && i < NLANG) ? LI[i].code : L"tr"; }
const wchar_t *LangNative(int i) { return (i >= 0 && i < NLANG) ? LI[i].native : L""; }
int LangCur(void) { return L_cur; }
const wchar_t *LangLocale(void) { return LI[L_cur].locale; }
const wchar_t *LangFont(void) { return LI[L_cur].font; }
wchar_t LangDec(void) { return LI[L_cur].dec; }
BOOL LangIsTr(void) { return L_cur == 0; }
BOOL LangIsRtl(void) { return LI[L_cur].prim == LANG_ARABIC; }

const wchar_t *TR(const wchar_t *s) {
    if (!L_tab || !s || !*s) return s;
    unsigned h = HashW(s) & (HSIZE - 1);
    for (int n = 0; n < HSIZE && L_hash[h]; n++, h = (h + 1) & (HSIZE - 1)) {
        int i = L_hash[h] - 1;
        if (!wcscmp(LD_SRC[i], s)) return L_tab[i] ? L_tab[i] : s;
    }
    return s;
}

static void LangSelect(int i) {
    L_cur = (i >= 0 && i < NLANG) ? i : 0;
    L_tab = LD_TAB[L_cur];
}
void LangInit(void) {
    static BOOL built = FALSE;
    if (!built) {
        built = TRUE;
        for (int i = 0; i < LD_N; i++) {
            unsigned h = HashW(LD_SRC[i]) & (HSIZE - 1);
            while (L_hash[h]) h = (h + 1) & (HSIZE - 1);
            L_hash[h] = (short)(i + 1);
        }
    }
    wchar_t v[16] = L"";
    GetPrivateProfileStringW(L"Ayarlar", L"Dil", L"", v, 16, g_ini);
    int sel = -1;
    for (int i = 0; i < NLANG && v[0]; i++) if (!lstrcmpiW(v, LI[i].code)) sel = i;
    if (sel < 0) {   // seçilmemişse Windows'un arayüz dili; desteklenmiyorsa İngilizce
        WORD prim = PRIMARYLANGID(GetUserDefaultUILanguage());
        sel = 1;
        for (int i = 0; i < NLANG; i++) if (LI[i].prim == prim) sel = i;
    }
    LangSelect(sel);
}
// dil menüsünden seçim: ayarı kaydeder ve metinleri hemen yeni dile geçirir (açık pencereler yeniden başlatınca yenilenir)
void LangSet(int i) { if (i < 0 || i >= NLANG) return; SaveSetting(L"Dil", LI[i].code); LangSelect(i); }
