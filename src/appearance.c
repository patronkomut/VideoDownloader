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
}
BOOL ToolbarVisible(int i) { return i<0 || i>=5 || !(hidden&(1<<i)); }
void AppearanceMenu(HMENU root) {
    HMENU colors=CreatePopupMenu(), bar=CreatePopupMenu();
    const wchar_t *themes[]={TR(L"Koyu"),TR(L"Gece mavisi"),TR(L"Yüksek kontrast")};
    const wchar_t *buttons[]={TR(L"Tür"),TR(L"Biçim"),TR(L"Kalite"),TR(L"Altyazı"),TR(L"Klasör")};
    for(int i=0;i<3;i++) AppendMenuW(colors,MF_STRING|(i==theme?MF_CHECKED:0),2000+i,themes[i]);
    for(int i=0;i<5;i++) AppendMenuW(bar,MF_STRING|(ToolbarVisible(i)?MF_CHECKED:0),2010+i,buttons[i]);
    AppendMenuW(bar,MF_SEPARATOR,0,NULL);
    AppendMenuW(bar,MF_STRING,2020,TR(L"Tümünü göster"));
    AppendMenuW(root,MF_POPUP,(UINT_PTR)colors,TR(L"Tema"));
    AppendMenuW(root,MF_POPUP,(UINT_PTR)bar,TR(L"Araç çubuğu"));
    AppendMenuW(root,MF_SEPARATOR,0,NULL);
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
        hidden=id==2020 ? 0 : hidden^(1<<(id-2010));
        SaveSettingInt(L"GizliAraclar",hidden);
        RECT r; GetClientRect(g_hwnd,&r); DlLayout(r.right); DlShow(TRUE);
    } else return FALSE;
    return TRUE;
}
