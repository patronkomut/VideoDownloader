#include "common.h"

// Background, header, controls, neutral text, actions, selection.
static const Palette palettes[]={
    { RGB(36,36,36),RGB(27,27,27),RGB(46,46,46),RGB(60,60,60),
      RGB(72,72,72),RGB(42,42,42),RGB(56,56,56),RGB(58,58,58),
      RGB(236,236,236),RGB(166,166,166),RGB(52,52,52),RGB(222,72,72),
      RGB(170,50,50),RGB(84,176,46),RGB(66,142,34),RGB(52,64,50) },
    { RGB(17,24,39),RGB(11,17,30),RGB(24,34,53),RGB(38,52,76),
      RGB(48,67,95),RGB(21,31,48),RGB(52,69,94),RGB(32,46,70),
      RGB(241,245,252),RGB(170,191,217),RGB(39,49,65),RGB(233,92,97),
      RGB(184,59,74),RGB(81,197,221),RGB(50,159,190),RGB(28,71,95) },
    { RGB(0,0,0),RGB(0,0,0),RGB(15,15,15),RGB(39,39,39),
      RGB(72,72,72),RGB(0,0,0),RGB(160,160,160),RGB(32,32,32),
      RGB(255,255,255),RGB(222,222,222),RGB(69,69,69),RGB(255,95,95),
      RGB(204,44,44),RGB(255,218,70),RGB(230,190,34),RGB(41,66,110) }
};
const Palette *g_palette=palettes;
static int theme, hidden;
void ThemeInit(void) {
    theme=GetSettingInt(L"Tema",0);
    if ((unsigned)theme>=ARRAYSIZE(palettes)) theme=0;
    g_palette=&palettes[theme];
    hidden=GetSettingInt(L"GizliAraclar",0)&31;
    // Biçim artık Kalite düğmesinde: eskiden yalnız biri gizlendiyse düğme görünür kalsın.
    if ((hidden&6)!=6) hidden&=~6;
}
BOOL ToolbarVisible(int i) { return i<0 || i>=5 || !(hidden&(1<<i)); }
int ThemeNow(void) { return theme; }
const wchar_t *ThemeName(int i) {
    static const wchar_t *names[]={L"Koyu",L"Gece mavisi",L"Yüksek kontrast"};
    return TR(names[i]);
}
// Windows'un açılır menüleri ve kaydırma çubukları programla aynı koyu görünümde olsun (Windows 10 1903 ve sonrası).
// Bu iki işlevin adı yok, yalnız sıra numarası var. Eski Windows'ta 135'in anlamı farklı olduğu için sürüme bakılır.
void DarkMenus(void) {
    typedef LONG (WINAPI *Version)(OSVERSIONINFOW *);
    OSVERSIONINFOW v={sizeof(v)};
    Version version=(Version)(void *)GetProcAddress(GetModuleHandleW(L"ntdll.dll"),"RtlGetVersion");
    if (!version || version(&v) || v.dwMajorVersion<10 || v.dwBuildNumber<18362) return;
    HMODULE ux=LoadLibraryW(L"uxtheme.dll");
    if (!ux) return;
    int (WINAPI *mode)(int)=(int (WINAPI *)(int))(void *)GetProcAddress(ux,MAKEINTRESOURCEA(135));
    void (WINAPI *flush)(void)=(void (WINAPI *)(void))(void *)GetProcAddress(ux,MAKEINTRESOURCEA(136));
    if (mode && flush) { mode(2); flush(); }   // 2: her zaman koyu
}
void DarkScroll(HWND h) {
    static HRESULT (WINAPI *set)(HWND,LPCWSTR,LPCWSTR);
    if (!set) {
        HMODULE ux=LoadLibraryW(L"uxtheme.dll");
        if (ux) set=(HRESULT (WINAPI *)(HWND,LPCWSTR,LPCWSTR))(void *)GetProcAddress(ux,"SetWindowTheme");
    }
    if (set) set(h,L"DarkMode_Explorer",NULL);
}
BOOL AppearanceChoose(int id) {
    if (id>=2000 && id<=2002) {
        // Existing registered window classes can retain a background brush.
        // Keep one immutable set per theme for the lifetime of the program.
        static HBRUSH cache[3][5];
        HBRUSH *handles[]={&g_brBg,&g_brPanel,&g_brWhite,&g_brEdit,&g_brRow};
        for(int i=0;i<5;i++) cache[theme][i]=*handles[i];
        theme=id-2000; g_palette=&palettes[theme];
        COLORREF colors[]={C_BG,C_PANEL,C_WHITE,C_EDIT,C_ROW};
        for(int i=0;i<5;i++) {
            if (!cache[theme][i]) cache[theme][i]=CreateSolidBrush(colors[i]);
            *handles[i]=cache[theme][i];
        }
        SaveSettingInt(L"Tema",theme);
        RedrawWindow(g_hwnd,NULL,NULL,RDW_INVALIDATE|RDW_ERASE|RDW_ALLCHILDREN|RDW_FRAME);
    } else if ((id>=2010 && id<=2014) || id==2020) {
        int bits=id==2011 || id==2012 ? 6 : 1<<(id-2010);   // Biçim ve Kalite aynı düğme
        hidden=id==2020 ? 0 : hidden^bits;
        SaveSettingInt(L"GizliAraclar",hidden);
        RECT r; GetClientRect(g_hwnd,&r); DlLayout(r.right); DlShow(SectionNow()==0);
    } else return FALSE;
    return TRUE;
}
