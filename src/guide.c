// Rehber: programın her özelliğinin nasıl kullanıldığını anlatan, kaydırılabilir yardım sayfası
#include "common.h"

enum { G_H1, G_H2, G_P, G_LI, G_KEY };
typedef struct { int k; const wchar_t *t; } GBlock;

static const GBlock G[] = {
    { G_H1, L"Hızlı başlangıç" },
    { G_LI, L"Tarayıcıda videonun adresini kopyala. YouTube'un yanında Instagram, TikTok, X (Twitter), Facebook, Twitch, Vimeo, Dailymotion, Reddit ve 1800'den fazla site desteklenir. Listede olmayan sitelerde de sayfadaki video bulunmaya çalışılır." },
    { G_LI, L"Giriş isteyen bir videoda (ör. özel Instagram gönderisi) program, bilgisayarındaki tarayıcının oturumunu otomatik dener. En sorunsuz Firefox ile çalışır: siteye Firefox'ta giriş yap, Firefox'u kapat ve TEKRAR DENE'ye bas." },
    { G_LI, L"Ayarlar > İndirme > \"İndirince küçült\" açıkken, verimsiz sıkıştırılmış videolar (çoğu sitenin H.264 videoları) indikten sonra arka planda AV1'e çevrilir ve genelde yarı yarıya küçülür. YouTube videoları zaten en küçük biçimde (AV1/Opus) indirilir." },
    { G_LI, L"Kitaplık sekmesinde \"Bağlantıyı yapıştır\"a bas (ya da Ctrl+V). İndirme hemen başlar ve listenin en üstünde ilerlemesi görünür." },
    { G_LI, L"İndirme bitince videoya çift tıkla: oynatıcı açılır." },

    { G_H1, L"Video ve oynatma listesi indirme" },
    { G_P,  L"Bağlantı düğmesinin yanındaki açılır seçenekler bir sonraki indirmeyi belirler. Seçimlerin hatırlanır." },
    { G_KEY, L"Tür\tBağlantı bir listenin içindeyse yalnızca o videoyu mu, yoksa listenin tamamını mı indireceğini seçersin. Liste indirmeleri Oynatma listeleri sekmesinde kendi klasörlerinde toplanır." },
    { G_KEY, L"Kalite\t\"En iyi\" videonun en yüksek çözünürlüğünü ve kare hızını (60 fps varsa 60 fps) seçer, aynı görüntüyü en küçük boyutta veren kodlayıcıyı tercih eder. 1080p, 720p gibi bir üst sınır seçersen dosya daha küçük olur. Yalnızca ses (MP3) de buradan seçilir." },
    { G_KEY, L"Altyazı\tVarsa Türkçe, İngilizce ya da ikisini birden indirir. Oynatıcıda V tuşuyla açıp kapatırsın." },
    { G_KEY, L"Kayıt yeri\tTek videoların kaydedileceği yer. Varsayılan: Videolar\\VideoDownloader." },
    { G_P,  L"İndirme satırındaki düğmelerle duraklatıp devam ettirebilir ya da iptal edebilirsin. Program kapanırsa yarım kalan indirmeyi daha sonra \"Devam\" ile kaldığı yerden sürdürürsün." },

    { G_H1, L"Kitaplık" },
    { G_P,  L"İndirdiğin, kaydettiğin ve editörde hazırladığın her şey burada listelenir. 4K Video Downloader+ ile indirdiğin videolar ve oynatma listeleri de otomatik olarak burada görünür; yeniden indirmen gerekmez." },
    { G_KEY, L"Sekmeler\tTümü, Video, Ses, Oynatma listeleri, Kayıtlar ve Düzenlenenler." },
    { G_KEY, L"Arama\tArama kutusuna yazdıkça liste süzülür." },
    { G_KEY, L"Sırala\tEklenme tarihi, ad, boyut ya da süre." },
    { G_KEY, L"Oynatma listesi\tSatıra çift tıkla ya da sağdaki oka bir kez tıkla: liste açılır. \"Geri\" (ya da Backspace) ile dönersin. Liste içindeki videolar YouTube'daki sırasıyla gösterilir." },
    { G_KEY, L"Seçenekler\tBir satıra sağ tıkla ya da sağdaki ⋮ simgesine bas: oynat, editöre ekle, dosyayı küçült, klasörde göster, bağlantıyı kopyala, oynatma listesine taşı, yeniden adlandır, sil." },
    { G_KEY, L"Çoklu seçim\tCtrl ya da Shift ile birden çok satır seç; Ctrl+A hepsini seçer. Delete seçilenleri siler, Enter oynatır." },
    { G_KEY, L"Yeni liste\tBoş bir oynatma listesi açar. Videoları sağ tık > \"Oynatma listesine taşı\" ile içine alırsın." },

    { G_H1, L"Oynatıcı" },
    { G_P,  L"Oynatıcı kendi penceresinde, programdan bağımsız çalışır: ana programı kapatsan da video oynamaya devam eder. Kitaplıktan yeni bir video açtığında aynı oynatıcı penceresi kullanılır." },
    { G_KEY, L"Sekmeler\tMüzik dinlerken ders videosu izlemek gibi: Kitaplıkta sağ tık > \"Yeni sekmede oynat\" (ya da orta tuş) açık olanı durdurmadan yanına yeni sekme açar. Her sekmenin sesi ve hızı ayrıdır; öne almadığın sekme de çalmaya devam eder." },
    { G_KEY, L"+ düğmesi\tTarayıcıdaki gibi yeni bir sekme açar ve içinde kitaplığını gösterir. Seçtiğin video ya da oynatma listesi o sekmede oynar; çalan sekmeler durmaz." },
    { G_KEY, L"Videoya tıkla\tDuraklat / devam et." },
    { G_KEY, L"Videoya çift tıkla\tTam ekran ile pencere arasında geç." },
    { G_KEY, L"Kontrol paneli\tVideo oynarken fare 2,5 saniye hareket etmezse alttaki panel ve imleç gizlenir; fareyi oynatınca geri gelir. Video duraklatıldığında panel açık kalır." },
    { G_KEY, L"Hız\t0,25x ile 4x arası hazır düğmeler, ya da kutuya istediğin değeri yaz (ör. 2.63) ve Enter'a bas. 0,05x ile 16x arası desteklenir; ses perdesi bozulmaz." },
    { G_KEY, L"Ses\tKaydırıcıyı sürükle, fare tekerleğini çevir ya da kutuya 0–150 arası bir değer yaz." },
    { G_KEY, L"Döngü\tKapalı → bu videoyu tekrarla → bütün listeyi tekrarla." },
    { G_H2, L"Oynatıcı kısayolları" },
    { G_KEY, L"Boşluk\tOynat / duraklat" },
    { G_KEY, L"← / →\t10 saniye geri / ileri (Shift ile 60 saniye)" },
    { G_KEY, L"↑ / ↓\tSesi 5 artır / azalt" },
    { G_KEY, L"[ / ]  ya da  - / +\tYavaşlat / hızlandır" },
    { G_KEY, L"Backspace\tHızı 1x'e döndür" },
    { G_KEY, L"F  ·  Esc\tTam ekran  ·  tam ekrandan çık" },
    { G_KEY, L"N  ·  P\tSonraki  ·  önceki video" },
    { G_KEY, L"M  ·  R  ·  L  ·  V\tSessiz  ·  döngü  ·  listeyi göster/gizle  ·  altyazı" },
    { G_KEY, L"Ctrl+Tab  ·  Ctrl+T  ·  Ctrl+W\tSonraki sekme  ·  yeni sekme  ·  sekmeyi kapat" },

    { G_H1, L"Ekran kaydı" },
    { G_P,  L"Bandicam benzeri ekran kaydedici. Kayıtlar ekran kartının donanım kodlayıcısıyla alınır: 60 fps akıcı görüntü, küçük dosya. Program bilgisayarına en uygun yöntemi ilk kayıtta kendisi seçer." },
    { G_KEY, L"Kaynak\tTam ekran (birden çok monitör varsa hangisi), tek bir pencere ya da fareyle seçtiğin bir bölge." },
    { G_KEY, L"FPS\t60 akıcı görüntü için, 30 daha küçük dosya için." },
    { G_KEY, L"Kalite\tDüşük (720p'ye küçültür, en küçük dosya), Orta (önerilen), Yüksek (en net). Dosya biçimi ve diğer kayıt seçenekleri Ayarlar > Ekran kaydı bölümündedir." },
    { G_KEY, L"Ses\tBilgisayar sesi ve mikrofon ayrı ayrı açılıp kapatılır; mikrofonu listeden seçersin." },
    { G_KEY, L"F9\tKaydı başlat / bitir. Program küçültülmüşken de çalışır." },
    { G_KEY, L"F10\tDuraklat / devam et. Duraklatılan kısımlar videoya girmez." },
    { G_KEY, L"F8\tAnlık tekrar açıkken son 30 saniyeyi kaydeder." },
    { G_P,  L"Kayıt sırasında ekranın üstünde küçük bir panel süreyi ve dosya boyutunu gösterir. Kayıt bitince dosya Kitaplık > Kayıtlar sekmesine düşer." },
    { G_H2, L"Oyun kaydı" },
    { G_P,  L"Oyunlar Windows Graphics Capture ile yakalanır (OBS'nin kullandığı yöntem). Oyun tam ekrana geçse, çözünürlüğünü ya da HDR ayarını değiştirse bile kayıt kesilmez; görüntü kısa bir an duraksayıp aynı dosyada sürer." },
    { G_LI, L"En iyi sonuç için oyunun görüntü ayarını \"Kenarlıksız pencere\" (Borderless) yap. GTA 5'te: Ayarlar > Grafik > Ekran Türü (Screen Type) > Kenarlıksız pencere." },
    { G_LI, L"Yalnızca oyunu kaydetmek için Kaynak > Bir pencere menüsünden oyunun penceresini seç; bildirimler ve masaüstü kayda girmez." },

    { G_H1, L"Editör" },
    { G_P,  L"Camtasia benzeri, dört izli bir düzenleyici: Yazı, Katman (logo, resim, küçük video), Video ve Müzik. Kitaplıkta bir videoya sağ tıklayıp \"Editöre ekle\" ile de başlayabilirsin." },
    { G_KEY, L"Ekleme\tÜstteki Video, Müzik, Yazı ve Katman düğmeleriyle dosya ya da yazı eklersin." },
    { G_KEY, L"Düzenleme\tKlipleri zaman çizelgesinde sürükle; kenarlarından tutup kırp. Kırmızı çizgi oynatma konumudur; çizelgeye tıklayarak taşırsın." },
    { G_KEY, L"Özellikler\tBir klibi seçince sağdaki panelde hız, ses, solma, renk, kırpma, konum, boyut, yazı tipi gibi ayarlar sekmeler halinde açılır. Değişiklik önizlemede anında görünür." },
    { G_KEY, L"Sağ tık\tKlip üzerinde: böl, kopyala, yapıştır, çoğalt, sesi ayrı parçaya al, kareyi dondur, sil. Cetvel üzerinde: işaret koy, tüm projeyi sığdır." },
    { G_KEY, L"Proje\tProjeyi kaydedip sonra kaldığın yerden açarsın." },
    { G_KEY, L"Dışa aktar\tMP4 (1080p, 720p, 4K), H.265 (yarı boyut), AV1, GIF ya da yalnızca MP3. Ekran kartı varsa onunla çok daha hızlı aktarılır. Efektsiz kesimlerde \"Kayıpsız ve anında\" seçeneği kaliteyi hiç düşürmeden saniyeler içinde kaydeder." },
    { G_KEY, L"Hareket\tKlibin Görüntü sekmesinde Hareket = \"Özel\" seçip baştaki ve sondaki yakınlaştırma/kaydırmayı ayarlarsın (anahtar kare)." },
    { G_KEY, L"Yeşil ekran\tKatmana tıkla, \"Arka planı kaldır\" = Yeşil ekran. Durdurunca önizleme gerçek sonucu gösterir." },
    { G_H2, L"Profesyonel editör (Shotcut)" },
    { G_P,  L"Daha büyük projeler için ücretsiz ve açık kaynaklı Shotcut bağlıdır: sınırsız video ve ses izi, her ayarda anahtar kare, yüzlerce efekt, renk düzeltme ve konuşmadan otomatik altyazı. Proje menüsünden \"Profesyonel editörde aç\" dediğinde buradaki projen (klipler, müzik, katmanlar, yazılar) Shotcut'a aktarılır. Kitaplıkta bir videoya sağ tıklayıp da açabilirsin. İlk kullanımda bir kez indirilir (yaklaşık 190 MB). Otomatik altyazı için Shotcut'ta Altyazılar > Konuşmayı yazıya dök (Speech to Text) kullanılır." },
    { G_H2, L"Editör kısayolları" },
    { G_KEY, L"Boşluk\tOynat / duraklat" },
    { G_KEY, L"S  ·  T  ·  M\tKırmızı çizgide böl  ·  yazı ekle  ·  işaret koy" },
    { G_KEY, L"Delete\tSeçili klibi sil" },
    { G_KEY, L"Ctrl+Z  ·  Ctrl+Y\tGeri al  ·  yinele" },
    { G_KEY, L"Ctrl+C  ·  Ctrl+V  ·  Ctrl+D\tKopyala  ·  yapıştır  ·  çoğalt" },
    { G_KEY, L"Ctrl+S\tProjeyi kaydet" },
    { G_KEY, L"← / →\t1 saniye (Shift ile 5 saniye, Ctrl ile 1 kare)" },
    { G_KEY, L",  ·  .\tBir kare geri  ·  ileri" },
    { G_KEY, L"Home  ·  End  ·  Z\tBaşa  ·  sona  ·  tüm projeyi sığdır" },
    { G_KEY, L"Ctrl + tekerlek\tZaman çizelgesini yakınlaştır / uzaklaştır" },

    { G_H1, L"Görseller" },
    { G_H2, L"Ekran görüntüsü" },
    { G_P, L"Adresi gir ve Git'e bas. Sayfa yüklenince tüm sayfayı tek PNG olarak kaydet." },
    { G_P, L"Albüm seçip fotoğrafları sürükle. Çift tıkla ve tekerlekle kaydır. Ctrl ile yakınlaştır. Ctrl+S ile kopyasını kaydet." },

    { G_H1, L"Dosyalar nerede?" },
    { G_KEY, L"Videolar\t%V" },
    { G_KEY, L"Oynatma listeleri\t%P" },
    { G_KEY, L"Ekran kayıtları\t%R  (Kitaplık'ta değiştirilebilir)" },
    { G_KEY, L"Editör çıktıları\t%E" },
    { G_P,  L"Program kurulum gerektirmez; tek bir .exe dosyasıdır. İlk açılışta gerekli araçları kendi klasörüne çıkarır ve Başlat menüsüne kısayol ekler." },
};
// seçili dildeki metin; "Dosyalar nerede?" satırlarında %V/%P/%R/%E gerçek klasör yoluyla değiştirilir
static const wchar_t *GT(int i) {
    const wchar_t *t = TR(G[i].t), *p = wcschr(t, L'%');
    if (!p || G[i].k != G_KEY) return t;
    const wchar_t *d = p[1] == L'V' ? g_dirV : p[1] == L'P' ? g_dirP : p[1] == L'R' ? g_dirR : p[1] == L'E' ? g_dirE : NULL;
    if (!d) return t;
    static wchar_t buf[1024];
    _snwprintf(buf, 1023, L"%.*ls%ls%ls", (int)(p - t), t, d, p + 2); buf[1023] = 0;
    return buf;
}

#define NG ((int)(sizeof(G) / sizeof(G[0])))

static HWND G_wnd;
static int G_y[NG + 1];        // her bloğun içerik koordinatındaki üst kenarı
static int G_h[NG];
static int G_total, G_scroll, G_w, G_navHover = -1;
static HFONT G_fH1, G_fH2;

#define NAV_W S(240)
#define CONTENT_MAX S(820)

static void ContentRect(int w, RECT *r) {
    int cw = w - NAV_W - S(48); if (cw > CONTENT_MAX) cw = CONTENT_MAX; if (cw < S(200)) cw = S(200);
    r->left = NAV_W + S(40); r->right = r->left + cw;
}
static HFONT BlockFont(int k) { return k == G_H1 ? G_fH1 : k == G_H2 ? G_fH2 : g_fNorm; }

static void Measure(HDC dc, int w) {
    RECT c; ContentRect(w, &c);
    int y = S(28), cw = c.right - c.left;
    for (int i = 0; i < NG; i++) {
        int k = G[i].k;
        if (k == G_H1 && i > 0) y += S(26);
        if (k == G_H2) y += S(10);
        G_y[i] = y;
        int hgt;
        SelectObject(dc, BlockFont(k));
        if (k == G_KEY) {
            const wchar_t *tab = wcschr(GT(i), L'\t');
            RECT r = { 0, 0, cw - S(198), 0 };
            DrawTextW(dc, tab ? tab + 1 : GT(i), -1, &r, DT_CALCRECT | DT_WORDBREAK | DT_NOPREFIX);
            hgt = r.bottom + S(12);
        } else {
            RECT r = { 0, 0, k == G_LI ? cw - S(32) : cw, 0 };
            DrawTextW(dc, GT(i), -1, &r, DT_CALCRECT | DT_WORDBREAK | DT_NOPREFIX);
            hgt = r.bottom + (k == G_H1 ? S(14) : k == G_H2 ? S(8) : S(10));
        }
        G_h[i] = hgt; y += hgt;
    }
    G_y[NG] = y;
    G_total = y + S(40);
}
static void UpdateScroll(void) {
    RECT cr; GetClientRect(G_wnd, &cr);
    int maxs = G_total - cr.bottom; if (maxs < 0) maxs = 0;
    if (G_scroll > maxs) G_scroll = maxs; if (G_scroll < 0) G_scroll = 0;
    SCROLLINFO si = { sizeof(si), SIF_RANGE | SIF_PAGE | SIF_POS, 0, G_total, (UINT)cr.bottom, G_scroll, 0 };
    SetScrollInfo(G_wnd, SB_VERT, &si, TRUE);
}
static void ScrollTo(int y) { G_scroll = y; UpdateScroll(); InvalidateRect(G_wnd, NULL, FALSE); }

// sol gezinme: başlık listesi
static int NavItemAt(int y) {
    int yy = S(64);
    for (int i = 0; i < NG; i++) if (G[i].k == G_H1) { if (y >= yy && y < yy + S(38)) return i; yy += S(38); }
    return -1;
}
static void Paint(HWND h) {
    PAINTSTRUCT ps; HDC dc0 = BeginPaint(h, &ps);
    RECT cr; GetClientRect(h, &cr);
    HDC dc = CreateCompatibleDC(dc0);
    HBITMAP bm = CreateCompatibleBitmap(dc0, cr.right, cr.bottom);
    HGDIOBJ obm = SelectObject(dc, bm);
    FillRect(dc, &cr, g_brBg);
    SetBkMode(dc, TRANSPARENT);
    if (G_w != cr.right) { G_w = cr.right; Measure(dc, cr.right); UpdateScroll(); }
    // içerik
    RECT c; ContentRect(cr.right, &c);
    int cur = 0;
    for (int i = 0; i < NG; i++) {
        int y = G_y[i] - G_scroll;
        if (G[i].k == G_H1 && G_y[i] <= G_scroll + S(80)) cur = i;
        if (y + G_h[i] < 0 || y > cr.bottom) continue;
        int k = G[i].k;
        SelectObject(dc, BlockFont(k));
        if (k == G_H1) {
            SetTextColor(dc, C_WHITE);
            RECT r = { c.left, y, c.right, y + G_h[i] };
            DrawTextW(dc, GT(i), -1, &r, DT_LEFT | DT_WORDBREAK | DT_NOPREFIX);
            RECT ln = { c.left, y + G_h[i] - S(6), c.left + S(40), y + G_h[i] - S(3) }; FillRectC(dc, &ln, C_GREEN);
        } else if (k == G_H2) {
            SetTextColor(dc, C_WHITE);
            RECT r = { c.left, y, c.right, y + G_h[i] };
            DrawTextW(dc, GT(i), -1, &r, DT_LEFT | DT_WORDBREAK | DT_NOPREFIX);
        } else if (k == G_P) {
            SetTextColor(dc, RGB(205, 205, 205));
            RECT r = { c.left, y, c.right, y + G_h[i] };
            DrawTextW(dc, GT(i), -1, &r, DT_LEFT | DT_WORDBREAK | DT_NOPREFIX);
        } else if (k == G_LI) {
            int n = 1; for (int j = i - 1; j >= 0 && G[j].k == G_LI; j--) n++;
            RECT b = { c.left, y, c.left + S(22), y + S(22) };
            FillRound(dc, &b, C_PANEL2, S(11));
            wchar_t t[8]; wsprintfW(t, L"%d", n); SelectObject(dc, g_fSmall); SetTextColor(dc, C_GREEN);
            DrawTextW(dc, t, -1, &b, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
            SelectObject(dc, g_fNorm); SetTextColor(dc, RGB(205, 205, 205));
            RECT r = { c.left + S(32), y + S(1), c.right, y + G_h[i] };
            DrawTextW(dc, GT(i), -1, &r, DT_LEFT | DT_WORDBREAK | DT_NOPREFIX);
        } else {
            const wchar_t *tab = wcschr(GT(i), L'\t');
            wchar_t key[96] = L""; if (tab) lstrcpynW(key, GT(i), (int)(tab - GT(i)) + 1 < 96 ? (int)(tab - GT(i)) + 1 : 96);
            RECT bg = { c.left, y, c.right, y + G_h[i] - S(4) }; FillRound(dc, &bg, C_PANEL, S(6));
            RECT kr = { c.left + S(12), y + S(4), c.left + S(176), y + G_h[i] - S(8) };
            SelectObject(dc, g_fSemi); SetTextColor(dc, C_GREEN);
            DrawTextW(dc, key, -1, &kr, DT_LEFT | DT_WORDBREAK | DT_NOPREFIX);
            RECT r = { c.left + S(190), y + S(4), c.right - S(8), y + G_h[i] };
            SelectObject(dc, g_fNorm); SetTextColor(dc, RGB(215, 215, 215));
            DrawTextW(dc, tab ? tab + 1 : GT(i), -1, &r, DT_LEFT | DT_WORDBREAK | DT_NOPREFIX);
        }
    }
    // sol gezinme paneli (sabit)
    RECT nav = { 0, 0, NAV_W, cr.bottom }; FillRect(dc, &nav, g_brPanel);
    RECT sep = { NAV_W, 0, NAV_W + 1, cr.bottom }; FillRectC(dc, &sep, C_SEP);
    RECT nt = { S(22), S(18), NAV_W - S(10), S(52) };
    SelectObject(dc, g_fBig); SetTextColor(dc, C_WHITE);
    DrawTextW(dc, TR(L"Rehber"), -1, &nt, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
    int yy = S(64);
    for (int i = 0; i < NG; i++) if (G[i].k == G_H1) {
        RECT r = { S(10), yy, NAV_W - S(10), yy + S(34) };
        if (i == cur) { FillRound(dc, &r, C_SELBG, S(6)); RECT b = { r.left, r.top + S(8), r.left + S(3), r.bottom - S(8) }; FillRectC(dc, &b, C_GREEN); }
        else if (i == G_navHover) FillRound(dc, &r, C_PANEL2, S(6));
        RECT t = r; t.left += S(14);
        SelectObject(dc, i == cur ? g_fSemi : g_fNorm); SetTextColor(dc, i == cur ? C_WHITE : C_GRAY);
        DrawTextW(dc, GT(i), -1, &t, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
        yy += S(38);
    }
    BitBlt(dc0, 0, 0, cr.right, cr.bottom, dc, 0, 0, SRCCOPY);
    SelectObject(dc, obm); DeleteObject(bm); DeleteDC(dc);
    EndPaint(h, &ps);
}

static LRESULT CALLBACK GuideProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    switch (m) {
    case WM_ERASEBKGND: return 1;
    case WM_PAINT: Paint(h); return 0;
    case WM_SIZE: G_w = 0; InvalidateRect(h, NULL, FALSE); return 0;
    case WM_MOUSEWHEEL: SetFocus(h); ScrollTo(G_scroll - GET_WHEEL_DELTA_WPARAM(w) * S(90) / WHEEL_DELTA); return 0;
    case WM_VSCROLL: {
        SCROLLINFO si = { sizeof(si), SIF_ALL }; GetScrollInfo(h, SB_VERT, &si);
        RECT cr; GetClientRect(h, &cr); int p = G_scroll;
        switch (LOWORD(w)) {
        case SB_LINEUP: p -= S(40); break; case SB_LINEDOWN: p += S(40); break;
        case SB_PAGEUP: p -= cr.bottom - S(40); break; case SB_PAGEDOWN: p += cr.bottom - S(40); break;
        case SB_THUMBTRACK: case SB_THUMBPOSITION: p = si.nTrackPos; break;
        case SB_TOP: p = 0; break; case SB_BOTTOM: p = G_total; break;
        }
        ScrollTo(p); return 0;
    }
    case WM_KEYDOWN: {
        RECT cr; GetClientRect(h, &cr);
        if (w == VK_DOWN) ScrollTo(G_scroll + S(40)); else if (w == VK_UP) ScrollTo(G_scroll - S(40));
        else if (w == VK_NEXT || w == VK_SPACE) ScrollTo(G_scroll + cr.bottom - S(40)); else if (w == VK_PRIOR) ScrollTo(G_scroll - cr.bottom + S(40));
        else if (w == VK_HOME) ScrollTo(0); else if (w == VK_END) ScrollTo(G_total);
        return 0;
    }
    case WM_MOUSEMOVE: {
        int x = GET_X_LPARAM(l), hv = x < NAV_W ? NavItemAt(GET_Y_LPARAM(l)) : -1;
        if (hv != G_navHover) {
            G_navHover = hv; RECT nav = { 0, 0, NAV_W, 4000 }; InvalidateRect(h, &nav, FALSE);
            TRACKMOUSEEVENT t = { sizeof(t), TME_LEAVE, h, 0 }; TrackMouseEvent(&t);
        }
        return 0;
    }
    case WM_MOUSELEAVE: if (G_navHover != -1) { G_navHover = -1; InvalidateRect(h, NULL, FALSE); } return 0;
    case WM_SETCURSOR:
        if (LOWORD(l) == HTCLIENT && G_navHover >= 0) { SetCursor(LoadCursor(NULL, IDC_HAND)); return TRUE; }
        break;
    case WM_LBUTTONDOWN: {
        SetFocus(h);
        if (GET_X_LPARAM(l) < NAV_W) { int i = NavItemAt(GET_Y_LPARAM(l)); if (i >= 0) ScrollTo(G_y[i] - S(20)); }
        return 0;
    }
    }
    return DefWindowProcW(h, m, w, l);
}

void GuideCreate(HWND parent) {
    WNDCLASSW wc = { 0 }; wc.lpfnWndProc = GuideProc; wc.hInstance = GetModuleHandleW(NULL);
    wc.lpszClassName = L"VDGuide"; wc.hCursor = LoadCursor(NULL, IDC_ARROW);
    RegisterClassW(&wc);
    G_fH1 = CreateFontW(-S(24), 0, 0, 0, FW_SEMIBOLD, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, LangFont() ? LangFont() : L"Segoe UI");
    G_fH2 = CreateFontW(-S(17), 0, 0, 0, FW_SEMIBOLD, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, LangFont() ? LangFont() : L"Segoe UI");
    G_wnd = CreateWindowW(L"VDGuide", L"", WS_CHILD | WS_VSCROLL, 0, 0, 10, 10, parent, NULL, NULL, NULL);
    DarkScroll(G_wnd);
}
void GuideLayout(int w, int h) { if (G_wnd) MoveWindow(G_wnd, 0, S(60), w, h - S(60) - S(32), TRUE); }
void GuideShow(BOOL show) { if (G_wnd) { ShowWindow(G_wnd, show ? SW_SHOW : SW_HIDE); if (show) SetFocus(G_wnd); } }
