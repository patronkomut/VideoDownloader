// VideoDownloader - zaman çizelgesini MLT (Shotcut motoru) proje biçimine çevirir.
// Bu dosya editor.c içine eklenir (#include); T, M ve zaman hesapları oradan gelir.
// Aynı dosya hem önizlemede (motor programın içinde) hem dışa aktarmada (melt) hem de Shotcut'ta açmak için kullanılır,
// bu yüzden ekranda görülen ile dışa aktarılan birebir aynıdır.
//
// Yapı (alttan üste): siyah zemin, [bulanık arka plan izi], V1 ana video (geçişler iç içe tractor olarak),
// katman izleri (çakışanlar ayrı izlere), yazı izleri, müzik izleri.

typedef struct { FILE *f; double fps; int W, H; } MW;

static int MFr(MW *w, double t) { return (int)floor(t * w->fps + 0.5); }
static void MPct(char *o, double x, double y, double ww, double hh, double op) {   // yüzde cinsinden dikdörtgen (önizleme boyutundan bağımsız)
    snprintf(o, 96, "%.4f%% %.4f%% %.4f%% %.4f%% %.4f", x, y, ww, hh, op);
}
static void MProp(MW *w, const char *n, const char *v) { fprintf(w->f, "<property name=\"%s\">%s</property>", n, v); }
static void MPropI(MW *w, const char *n, int v) { fprintf(w->f, "<property name=\"%s\">%d</property>", n, v); }
static void MPropD(MW *w, const char *n, double v) { fprintf(w->f, "<property name=\"%s\">%.4f</property>", n, v); }
static void MFilterBeg(MW *w, const char *svc, int in, int out) {
    if (in >= 0) fprintf(w->f, "  <filter in=\"%d\" out=\"%d\">", in, out); else fprintf(w->f, "  <filter>");
    MProp(w, "mlt_service", svc);
}
static void MFilterEnd(MW *w) { fprintf(w->f, "</filter>\n"); }
static void MAv(MW *w, int in, int out, const char *name, const char *k1, const char *v1, const char *k2, const char *v2, const char *k3, const char *v3) {
    char svc[64]; snprintf(svc, sizeof svc, "avfilter.%s", name);
    MFilterBeg(w, svc, in, out);
    char k[48];
    if (k1) { snprintf(k, sizeof k, "av.%s", k1); MProp(w, k, v1); }
    if (k2) { snprintf(k, sizeof k, "av.%s", k2); MProp(w, k, v2); }
    if (k3) { snprintf(k, sizeof k, "av.%s", k3); MProp(w, k, v3); }
    MFilterEnd(w);
}
// medya üreticisi; speed < 0 ters oynatma
static void MProducer(MW *w, const char *id, const Media *m, double speed, int len) {
    fprintf(w->f, " <producer id=\"%s\" in=\"0\" out=\"%d\">", id, len - 1);
    MPropI(w, "length", len); MProp(w, "eof", "pause");
    fprintf(w->f, "<property name=\"resource\">");
    BOOL tw = !m->isImage && fabs(speed - 1) > 0.0005;
    if (tw) fprintf(w->f, "%.4f:", speed);
    XmlEsc(w->f, m->path);
    fprintf(w->f, "</property>");
    if (tw) { MProp(w, "mlt_service", "timewarp"); MPropD(w, "warp_speed", speed); MPropI(w, "warp_pitch", 1); }
    if (m->isImage) MPropI(w, "ttl", 1);
    fprintf(w->f, "\n");
}
static void MProducerEnd(MW *w) { fprintf(w->f, " </producer>\n"); }

// ses kazancı ve belir/kaybol (dB anahtar kareleri)
static void MVolume(MW *w, int in, int out, double vol, BOOL mute, int fi, int fo) {
    int L = out - in + 1;
    if (mute || vol < 0.001) { MFilterBeg(w, "volume", in, out); MProp(w, "level", "-90"); MFilterEnd(w); return; }
    if (fabs(vol - 1) > 0.01) { char v[32]; snprintf(v, 32, "%.2f", 20 * log10(vol)); MFilterBeg(w, "volume", in, out); MProp(w, "level", v); MFilterEnd(w); }
    if (fi || fo) {
        char k[160]; int n = 0;
        if (fi) n += snprintf(k + n, sizeof k - n, "0=-60;%d=0", fi);
        if (fo) n += snprintf(k + n, sizeof k - n, "%s%d=0;%d=-60", n ? ";" : "", L - 1 - fo, L - 1);
        MFilterBeg(w, "volume", in, out); MProp(w, "level", k); MFilterEnd(w);
    }
}
// ---------- anahtar kareli ayarlar: "kare=değer;kare=değer" (MLT animasyon dizisi, süzgecin başına göre) ----------
typedef double (*KMap)(double);
static double kmBri(double v) { return v / 200.0; }
static double kmOne(double v) { return 1 + v / 100.0; }
static double kmTemp(double v) { return 6500 - v * 35; }
static double kmSharp(double v) { return v / 50.0; }
static double kmBlur(double v) { return v / 8.0; }
static double kmVign(double v) { return v <= 0 ? 0 : 0.2 + v / 100.0 * 0.9; }
static double kmDb(double v) { return v <= 0.5 ? -90 : 20 * log10(v / 100.0); }
static int KfAnim(MW *w, const KF *kf, int n, int key, double base, KMap fn, int L, char *out, int cap) {
    if (!KfCount(kf, n, key)) { snprintf(out, cap, "%.4f", fn(base)); return 0; }
    int len = 0, last = -1;
    for (int i = 0; i < n && len < cap - 40; i++) if (kf[i].key == key) {
        int f = MFr(w, kf[i].t); if (f < 0) f = 0; if (f > L - 1) f = L - 1;
        if (f == last) continue;
        len += snprintf(out + len, cap - len, "%s%d=%.4f", len ? ";" : "", f, fn(kf[i].v)); last = f;
    }
    return 1;
}
// ---------- V1 klibinin görüntü efektleri (dışa aktarmadaki BuildVChain'in MLT karşılığı) ----------
static void MClipFilters(MW *w, int i, int pin, int pout) {
    VClip *c = &T.v[i]; Media *m = &M[c->m];
    int L = pout - pin + 1; char b[400], r1[96], r2[96];
    if (c->flip) MAv(w, pin, pout, "hflip", 0, 0, 0, 0, 0, 0);
    if (c->rot == 2) { MAv(w, pin, pout, "hflip", 0, 0, 0, 0, 0, 0); MAv(w, pin, pout, "vflip", 0, 0, 0, 0, 0, 0); }
    if (c->fit == 2) { MFilterBeg(w, "crop", pin, pout); MPropI(w, "center", 1); MFilterEnd(w); }
    if (c->fit == 1 && c->rot != 1 && c->rot != 3) {   // bulanık arka plan: kenarlar saydam kalsın (alttaki bulanık iz görünsün)
        MFilterBeg(w, "affine", pin, pout); MProp(w, "transition.rect", "0% 0% 100% 100% 1"); MPropI(w, "transition.fill", 1); MPropI(w, "transition.distort", 0);
        MProp(w, "transition.valign", "middle"); MProp(w, "transition.halign", "center"); MProp(w, "background", "color:#00000000"); MPropI(w, "transition.threads", 0);
        MFilterEnd(w);
    }
    if (c->rot == 1 || c->rot == 3) {   // 90°/270°: görüntüyü çerçeve içinde döndür ve sığdır
        double sw = m->w > 0 ? m->w : 16, sh = m->h > 0 ? m->h : 9, s1 = (double)w->W / sw, s2 = (double)w->H / sh, s = s1 < s2 ? s1 : s2;
        double fw = sw * s, fh = sh * s, k1 = w->W / fh, k2 = w->H / fw, k = k1 < k2 ? k1 : k2;
        MFilterBeg(w, "affine", pin, pout);
        MPropD(w, "transition.fix_rotate_x", c->rot == 1 ? 90.0 : -90.0); MPropD(w, "transition.scale_x", k); MPropD(w, "transition.scale_y", k);
        MPropI(w, "transition.fill", 1); MPropI(w, "transition.distort", 0); MProp(w, "background", "color:#00000000"); MPropI(w, "transition.threads", 0);
        MFilterEnd(w);
    }
    // yakınlaştırma / Ken Burns / anahtar kare
    BOOL anim = (c->kb == 1 || c->kb == 2 || (c->kb == 3 && (c->zoom > 100 || c->zoom2 > 100))) && L > 2;
    if (anim || (c->zoom > 100 && c->kb != 3)) {
        double z1 = c->zoom / 100.0, z2 = z1, x1 = 0.5 + c->panx / 200.0, x2 = x1, y1 = 0.5 + c->pany / 200.0, y2 = y1;
        const char *ease = "";
        if (c->kb == 1 || c->kb == 2) { z1 = c->kb == 1 ? 1.0 : 1.18; z2 = c->kb == 1 ? 1.18 : 1.0; x1 = x2 = y1 = y2 = 0.5; ease = "c"; }
        else if (c->kb == 3) { z2 = c->zoom2 / 100.0; x2 = 0.5 + c->panx2 / 200.0; y2 = 0.5 + c->pany2 / 200.0; ease = c->ease ? "c" : ""; }
        if (z1 < 1) z1 = 1; if (z2 < 1) z2 = 1;
        MPct(r1, -(z1 - 1) * x1 * 100, -(z1 - 1) * y1 * 100, z1 * 100, z1 * 100, 1);
        MPct(r2, -(z2 - 1) * x2 * 100, -(z2 - 1) * y2 * 100, z2 * 100, z2 * 100, 1);
        if (anim) snprintf(b, sizeof b, "0%s=%s;%d=%s", ease, r1, L - 1, r2); else lstrcpyA(b, r1);
        MFilterBeg(w, "affine", pin, pout);
        MProp(w, "transition.rect", b); MPropI(w, "transition.fill", 1); MPropI(w, "transition.distort", 0);
        MProp(w, "transition.valign", "top"); MProp(w, "transition.halign", "left");
        MProp(w, "background", "color:#00000000"); MPropI(w, "transition.threads", 0);
        MFilterEnd(w);
    }
    // renk
    const KF *kf = c->kf; int nk = c->nkf;
    if (c->bri || c->con || c->sat || KfCount(kf, nk, K_BRI) || KfCount(kf, nk, K_CON) || KfCount(kf, nk, K_SAT)) {
        char a1[400], a2[400], a3[400];
        KfAnim(w, kf, nk, K_BRI, c->bri, kmBri, L, a1, 400); KfAnim(w, kf, nk, K_CON, c->con, kmOne, L, a2, 400); KfAnim(w, kf, nk, K_SAT, c->sat, kmOne, L, a3, 400);
        MAv(w, pin, pout, "eq", "brightness", a1, "contrast", a2, "saturation", a3);
    }
    if (c->temp || KfCount(kf, nk, K_TEMP)) { KfAnim(w, kf, nk, K_TEMP, c->temp, kmTemp, L, b, 400); MAv(w, pin, pout, "colortemperature", "temperature", b, 0, 0, 0, 0); }
    switch (c->filter) {
    case 1: MAv(w, pin, pout, "hue", "s", "0", 0, 0, 0, 0); break;
    case 2: MFilterBeg(w, "avfilter.colorchannelmixer", pin, pout);
            MProp(w, "av.rr", "0.393"); MProp(w, "av.rg", "0.769"); MProp(w, "av.rb", "0.189"); MProp(w, "av.gr", "0.349"); MProp(w, "av.gg", "0.686");
            MProp(w, "av.gb", "0.168"); MProp(w, "av.br", "0.272"); MProp(w, "av.bg", "0.534"); MProp(w, "av.bb", "0.131"); MFilterEnd(w); break;
    case 3: MAv(w, pin, pout, "eq", "contrast", "1.08", "saturation", "0.85", 0, 0);
            MFilterBeg(w, "avfilter.colorbalance", pin, pout); MProp(w, "av.rs", "-0.06"); MProp(w, "av.bs", "0.08"); MProp(w, "av.rh", "0.08"); MProp(w, "av.bh", "-0.06"); MFilterEnd(w); break;
    case 4: MAv(w, pin, pout, "eq", "saturation", "1.4", "contrast", "1.05", 0, 0); break;
    case 5: MAv(w, pin, pout, "curves", "preset", "vintage", 0, 0, 0, 0); break;
    case 6: MAv(w, pin, pout, "colortemperature", "temperature", "4500", 0, 0, 0, 0); break;
    case 7: MAv(w, pin, pout, "colortemperature", "temperature", "9000", 0, 0, 0, 0); break;
    case 8: MAv(w, pin, pout, "curves", "preset", "strong_contrast", 0, 0, 0, 0); MAv(w, pin, pout, "eq", "saturation", "0.8", 0, 0, 0, 0); break;
    case 9: MAv(w, pin, pout, "curves", "preset", "cross_process", 0, 0, 0, 0); break;
    }
    if (c->sharp > 0 || KfCount(kf, nk, K_SHARP)) { KfAnim(w, kf, nk, K_SHARP, c->sharp, kmSharp, L, b, 400); MAv(w, pin, pout, "unsharp", "luma_amount", b, 0, 0, 0, 0); }
    if (c->blur > 0 || KfCount(kf, nk, K_BLUR)) { KfAnim(w, kf, nk, K_BLUR, c->blur, kmBlur, L, b, 400); MAv(w, pin, pout, "gblur", "sigma", b, 0, 0, 0, 0); }
    if (c->vign > 0 || KfCount(kf, nk, K_VIGN)) { KfAnim(w, kf, nk, K_VIGN, c->vign, kmVign, L, b, 400); MAv(w, pin, pout, "vignette", "angle", b, 0, 0, 0, 0); }
    // efekt tarayıcısından eklenen efektler (yoğunluk anahtar kareli olabilir)
    for (int q = 0; q < 4; q++) {
        int id = c->fx[q]; if (id <= 0 || id >= NFX) continue;
        const FxDef *fd = &FX[id]; char svc[64]; snprintf(svc, sizeof svc, "avfilter.%s", fd->filt);
        MFilterBeg(w, svc, pin, pout);
        for (int pp = 0; pp < 2; pp++) {
            const char *pn = pp ? fd->p2 : fd->p1; if (!pn) continue;
            double A = pp ? fd->a2 : fd->a1, B = pp ? fd->b2 : fd->b1; int isInt = pp ? fd->int2 : fd->int1;
            char v[400]; int len = 0;
            if (!KfCount(kf, nk, K_FX0 + q)) { double x = A + B * c->fxa[q]; if (isInt) snprintf(v, sizeof v, "%d", (int)floor(x + 0.5)); else snprintf(v, sizeof v, "%.4f", x); }
            else {
                int last = -1;
                for (int i = 0; i < nk && len < (int)sizeof v - 40; i++) if (kf[i].key == K_FX0 + q) {
                    int f = MFr(w, kf[i].t); if (f < 0) f = 0; if (f > L - 1) f = L - 1; if (f == last) continue; last = f;
                    double x = A + B * kf[i].v;
                    if (isInt) len += snprintf(v + len, sizeof v - len, "%s%d=%d", len ? ";" : "", f, (int)floor(x + 0.5));
                    else len += snprintf(v + len, sizeof v - len, "%s%d=%.4f", len ? ";" : "", f, x);
                }
            }
            char k[48]; snprintf(k, sizeof k, "av.%s", pn); MProp(w, k, v);
        }
        if (fd->fk) { char k[48]; snprintf(k, sizeof k, "av.%s", fd->fk); MProp(w, k, fd->fv); }
        if (fd->fk2) { char k[48]; snprintf(k, sizeof k, "av.%s", fd->fk2); MProp(w, k, fd->fv2); }
        MFilterEnd(w);
    }
    // belir / kaybol (siyahtan)
    double d = VEff(i), fd = d / 3 > 1 ? 1 : d / 3; int fdF = MFr(w, fd);
    if ((c->fin || c->fout) && fdF > 0) {
        int n = 0;
        if (c->fin) n += snprintf(b + n, sizeof b - n, "0=0;%d=1", fdF);
        if (c->fout) n += snprintf(b + n, sizeof b - n, "%s%d=1;%d=0", n ? ";" : "", L - 1 - fdF, L - 1);
        MFilterBeg(w, "brightness", pin, pout); MProp(w, "level", b); MPropI(w, "alpha", 1); MFilterEnd(w);
    }
    // ses
    if (m->hasAudio && !m->isImage) {
        if (c->denoise) { MAv(w, pin, pout, "highpass", "f", "80", 0, 0, 0, 0); MAv(w, pin, pout, "afftdn", "nf", "-25", 0, 0, 0, 0); }
        if (!c->mute && KfCount(kf, nk, K_VOL)) {   // ses seviyesi anahtar kareli
            KfAnim(w, kf, nk, K_VOL, c->vol * 100, kmDb, L, b, 400); MFilterBeg(w, "volume", pin, pout); MProp(w, "level", b); MFilterEnd(w);
            MVolume(w, pin, pout, 1.0, FALSE, c->fin ? fdF : 0, c->fout ? fdF : 0);
        } else MVolume(w, pin, pout, c->vol, c->mute, c->fin ? fdF : 0, c->fout ? fdF : 0);
    }
}
// geçiş türü -> MLT luma haritası ("" = çapraz geçiş)
static const char *MLuma(int tr) {
    switch (tr) {
    case 5: return "%luma01.pgm";   // sola sil
    case 6: return "%luma01.pgm";   // sağa sil (ters)
    case 7: case 13: return "%luma01.pgm";
    case 8: return "%luma01.pgm";
    case 9: return "%luma02.pgm";
    case 10: return "%luma16.pgm";  // daire açılım
    case 11: return "%luma16.pgm";
    case 12: return "%luma18.pgm";  // dairesel sil
    }
    return "";
}
// V1 kliplerinin kaynakta (üretici zamanında) başlangıç karesi ve uzunluğu
static void MClipRange(MW *w, int i, int *pin, int *len, double *sp, int *plen) {
    VClip *c = &T.v[i]; Media *m = &M[c->m];
    *len = MFr(w, VEff(i)); if (*len < 1) *len = 1;
    if (m->isImage) { *sp = 1; *pin = 0; *plen = *len + 2; return; }
    double s = c->speed > 0 ? c->speed : 1;
    *sp = c->rev ? -s : s;
    *plen = MFr(w, m->dur / s) + 2;
    *pin = c->rev ? MFr(w, (m->dur - c->out) / s) : MFr(w, c->in / s);
    if (*pin < 0) *pin = 0;
}
// zaman aralığına göre izlere dağıtma (çakışanlar bir üst ize); dönüş: iz sayısı
static int MAssign(int n, const double *st, const double *du, int *trk) {
    double endT[MAXA + MAXT + MAXO]; int nt = 0;
    int ord[MAXA + MAXT + MAXO]; for (int k = 0; k < n; k++) ord[k] = k;
    for (int x = 0; x < n; x++) for (int y = x + 1; y < n; y++) if (st[ord[y]] < st[ord[x]]) { int t = ord[x]; ord[x] = ord[y]; ord[y] = t; }
    for (int q = 0; q < n; q++) {
        int k = ord[q], t = 0;
        while (t < nt && endT[t] > st[k] + 0.001) t++;
        if (t == nt) nt++;
        endT[t] = st[k] + du[k]; trk[k] = t;
    }
    return nt;
}
// kullanıcının iz numaralarına göre MLT izleri; aynı izde çakışma olursa (olmamalı) alt izlere bölünür. Yüksek numara üstte.
static int MTrk(int ty, int n, const double *st, const double *du, int *tk) {
    int nt = 0;
    for (int r = 0; r < MAXTRK; r++) {
        int idx[MAXA + MAXT + MAXO], m = 0;
        for (int k = 0; k < n; k++) if (*SpTrk(ty, k) == r) idx[m++] = k;
        if (!m) continue;
        double s2[MAXA + MAXT + MAXO], d2[MAXA + MAXT + MAXO]; int t2[MAXA + MAXT + MAXO];
        for (int i = 0; i < m; i++) { s2[i] = st[idx[i]]; d2[i] = du[idx[i]]; }
        int sub = MAssign(m, s2, d2, t2);
        for (int i = 0; i < m; i++) tk[idx[i]] = nt + t2[i];
        nt += sub;
    }
    return nt;
}
static void MBlank(MW *w, int frames) { if (frames > 0) fprintf(w->f, "  <blank length=\"%d\"/>\n", frames); }

static BOOL WriteMltFull(const wchar_t *file) {
    wchar_t dir[MAX_PATH], tmp[MAX_PATH], *leaf = NULL;
    DWORD pathLen = GetFullPathNameW(file, MAX_PATH, dir, &leaf);
    if (!pathLen || pathLen >= MAX_PATH || !leaf) return FALSE;
    *leaf = 0;
    if (!GetTempFileNameW(dir, L"mlt", 0, tmp)) return FALSE;
    FILE *f = _wfopen(tmp, L"wb");
    if (!f) { DeleteFileW(tmp); return FALSE; }
    xmlFailed = FALSE;
    MW w; w.f = f; w.fps = ProjFps(); ProjWH(MW_short, &w.W, &w.H);
    int fpsN = (int)(w.fps * 1000 + 0.5), fpsD = 1000;
    if (fpsN % 1000 == 0) { fpsN /= 1000; fpsD = 1; }
    w.fps = (double)fpsN / fpsD;
    double end = TimelineEnd(); if (end < TotalDur()) end = TotalDur(); if (end < 0.5) end = 0.5;
    int E = MFr(&w, end) + 1;
    char b[512];
    fprintf(f, "<?xml version=\"1.0\" encoding=\"utf-8\"?>\n<mlt LC_NUMERIC=\"C\" version=\"7.0.0\" title=\"VideoDownloader\" producer=\"main_bin\">\n");
    fprintf(f, " <profile description=\"VideoDownloader\" width=\"%d\" height=\"%d\" progressive=\"1\" sample_aspect_num=\"1\" sample_aspect_den=\"1\" display_aspect_num=\"%d\" display_aspect_den=\"%d\" frame_rate_num=\"%d\" frame_rate_den=\"%d\" colorspace=\"709\"/>\n",
            w.W, w.H, w.W, w.H, fpsN, fpsD);
    fprintf(f, " <playlist id=\"main_bin\">"); MPropI(&w, "xml_retain", 1); fprintf(f, "</playlist>\n");
    fprintf(f, " <producer id=\"black\" in=\"0\" out=\"%d\">", E - 1);
    MPropI(&w, "length", E); MProp(&w, "eof", "pause"); MProp(&w, "resource", "0"); MProp(&w, "aspect_ratio", "1"); MProp(&w, "mlt_service", "color"); MProp(&w, "mlt_image_format", "rgba"); MPropI(&w, "set.test_audio", 0);
    fprintf(f, "</producer>\n <playlist id=\"background\"><entry producer=\"black\" in=\"0\" out=\"%d\"/></playlist>\n", E - 1);

    // Base and background, plus at most one separate track per overlapping clip.
    enum { trackCapacity = 2 + MAXO + MAXT + MAXA };
    char trk[trackCapacity][16]; int ntrk = 0, isAudio[trackCapacity] = { 0 };
    // ---- V1 üreticileri (efektler üreticiye bağlı: geçişlerde de aynen uygulanır) ----
    int pin[MAXV], len[MAXV], ovF[MAXV]; BOOL anyBlur = FALSE;
    for (int i = 0; i < T.nv; i++) {
        double sp; int plen; MClipRange(&w, i, &pin[i], &len[i], &sp, &plen);
        if (pin[i] + len[i] > plen) plen = pin[i] + len[i] + 1;
        ovF[i] = i < T.nv - 1 ? MFr(&w, Ov(i)) : 0;
        char id[16]; snprintf(id, 16, "v%d", i);
        MProducer(&w, id, &M[T.v[i].m], sp, plen);
        MClipFilters(&w, i, pin[i], pin[i] + len[i] - 1);
        MProducerEnd(&w);
        if (T.v[i].fit == 1) anyBlur = TRUE;
    }
    for (int i = 0; i + 1 < T.nv; i++) if (ovF[i] > len[i] / 2) ovF[i] = len[i] / 2;
    // ---- bulanık arka plan izi (yalnızca "Bulanık arka plan" seçili klipler) ----
    if (anyBlur) {
        for (int i = 0; i < T.nv; i++) if (T.v[i].fit == 1) {
            char id[16]; snprintf(id, 16, "bg%d", i); double sp; int a, l, plen; MClipRange(&w, i, &a, &l, &sp, &plen);
            if (a + l > plen) plen = a + l + 1;
            MProducer(&w, id, &M[T.v[i].m], sp, plen);
            MFilterBeg(&w, "crop", a, a + l - 1); MPropI(&w, "center", 1); MFilterEnd(&w);
            MAv(&w, a, a + l - 1, "boxblur", "luma_radius", "min(w,h)/12", "luma_power", "2", 0, 0);
            MFilterBeg(&w, "volume", a, a + l - 1); MProp(&w, "level", "-90"); MFilterEnd(&w);
            MProducerEnd(&w);
        }
        fprintf(f, " <playlist id=\"blurbg\">\n");
        int pos = 0;
        for (int i = 0; i < T.nv; i++) {
            int st = MFr(&w, VStart(i));
            if (T.v[i].fit == 1) { MBlank(&w, st - pos); fprintf(f, "  <entry producer=\"bg%d\" in=\"%d\" out=\"%d\"/>\n", i, pin[i], pin[i] + len[i] - 1); pos = st + len[i]; }
        }
        fprintf(f, " </playlist>\n");
        lstrcpyA(trk[ntrk++], "blurbg");
    }
    // ---- V1: geçişler iç içe tractor ----
    for (int i = 0; i + 1 < T.nv; i++) {
        int d = ovF[i]; if (d < 1) continue;
        int tr = T.v[i].trans; if (tr < 1 || tr >= NTRANS) tr = 1;
        int aOut = pin[i] + len[i] - 1, bIn = pin[i + 1];
        if (tr == 2 || tr == 3) {   // siyaha/beyaza geçiş: her iki taraf ortada siyaha iner
            int h = d / 2 > 0 ? d / 2 : 1;
            fprintf(f, " <playlist id=\"tA%d\"><entry producer=\"v%d\" in=\"%d\" out=\"%d\">", i, i, aOut - d + 1, aOut);
            fprintf(f, "<filter>"); MProp(&w, "mlt_service", "brightness"); snprintf(b, sizeof b, "0=1;%d=0", h); MProp(&w, "level", b); fprintf(f, "</filter>");
            fprintf(f, "</entry></playlist>\n");
            fprintf(f, " <playlist id=\"tB%d\"><entry producer=\"v%d\" in=\"%d\" out=\"%d\">", i, i + 1, bIn, bIn + d - 1);
            fprintf(f, "<filter>"); MProp(&w, "mlt_service", "brightness"); snprintf(b, sizeof b, "0=0;%d=0;%d=1", h, d - 1); MProp(&w, "level", b); fprintf(f, "</filter>");
            fprintf(f, "</entry></playlist>\n");
            fprintf(f, " <tractor id=\"tr%d\" in=\"0\" out=\"%d\">\n  <track producer=\"tA%d\"/>\n  <track producer=\"tB%d\"/>\n", i, d - 1, i, i);
            fprintf(f, "  <transition in=\"0\" out=\"%d\">", d - 1); MPropI(&w, "a_track", 0); MPropI(&w, "b_track", 1); MProp(&w, "mlt_service", "luma");
            snprintf(b, sizeof b, "0=0;%d=0;%d=1", h - 1, h); MProp(&w, "progress", b); fprintf(f, "</transition>\n");
        } else {
            fprintf(f, " <tractor id=\"tr%d\" in=\"0\" out=\"%d\">\n  <track producer=\"v%d\" in=\"%d\" out=\"%d\"/>\n  <track producer=\"v%d\" in=\"%d\" out=\"%d\"/>\n",
                    i, d - 1, i, aOut - d + 1, aOut, i + 1, bIn, bIn + d - 1);
            fprintf(f, "  <transition in=\"0\" out=\"%d\">", d - 1); MPropI(&w, "a_track", 0); MPropI(&w, "b_track", 1); MProp(&w, "mlt_service", "luma");
            const char *lu = MLuma(tr); if (*lu) { MProp(&w, "resource", lu); MPropD(&w, "softness", tr == 13 ? 0.5 : 0.08); }
            if (tr == 6 || tr == 8) MPropI(&w, "invert", 1);
            fprintf(f, "</transition>\n");
        }
        fprintf(f, "  <transition in=\"0\" out=\"%d\">", d - 1); MPropI(&w, "a_track", 0); MPropI(&w, "b_track", 1); MProp(&w, "mlt_service", "mix"); MPropI(&w, "always_active", 1); MPropD(&w, "start", 0); MPropD(&w, "end", 1); MPropI(&w, "sum", 0);
        fprintf(f, "</transition>\n </tractor>\n");
    }
    fprintf(f, " <playlist id=\"V1\">"); MPropI(&w, "shotcut:video", 1); MProp(&w, "shotcut:name", "V1"); fprintf(f, "\n");
    for (int i = 0; i < T.nv; i++) {
        int head = i > 0 ? ovF[i - 1] : 0, tail = ovF[i];
        int a = pin[i] + head, z = pin[i] + len[i] - 1 - tail;
        if (z >= a) fprintf(f, "  <entry producer=\"v%d\" in=\"%d\" out=\"%d\"/>\n", i, a, z);
        if (tail > 0) fprintf(f, "  <entry producer=\"tr%d\" in=\"0\" out=\"%d\"/>\n", i, tail - 1);
    }
    fprintf(f, " </playlist>\n");
    lstrcpyA(trk[ntrk++], "V1");

    // ---- katmanlar ----
    if (T.no) {
        double st[MAXO], du[MAXO]; int tk[MAXO];
        for (int k = 0; k < T.no; k++) { st[k] = T.o[k].start; du[k] = T.o[k].out - T.o[k].in; }
        int nt = MTrk(4, T.no, st, du, tk);
        for (int k = 0; k < T.no; k++) {
            OClip *o = &T.o[k]; Media *m = &M[o->m]; char id[16]; snprintf(id, 16, "o%d", k);
            int l = MFr(&w, du[k]); if (l < 1) l = 1;
            int a = m->isImage ? 0 : MFr(&w, o->in), plen = m->isImage ? l + 2 : MFr(&w, m->dur) + 2; if (a + l > plen) plen = a + l + 1;
            MProducer(&w, id, m, 1, plen);
            int z = a + l - 1;
            if (o->key == 1 || o->key == 2) {
                char sim[16]; snprintf(sim, 16, "%.3f", o->ksim / 100.0);
                MAv(&w, a, z, "chromakey", "color", o->key == 1 ? "0x00ff00" : "0x0000ff", "similarity", sim, "blend", "0.08");
                MAv(&w, a, z, "despill", "type", o->key == 1 ? "green" : "blue", 0, 0, 0, 0);
            }
            double ow = o->scale, oh = (m->w > 0 && m->h > 0) ? ow * w.W / w.H * m->h / m->w : ow * w.W / w.H * 9 / 16;
            double ox = o->x - ow / 2, oy = o->y - oh / 2, op = o->op / 100.0;
            double fdd = du[k] / 3 > 0.6 ? 0.6 : du[k] / 3; int fd = MFr(&w, fdd);
            char ra[96], rb[96]; MPct(ra, ox, oy, ow, oh, 0); MPct(rb, ox, oy, ow, oh, op);
            static char rect[8192];
            if (KfCount(o->kf, o->nkf, K_OX) || KfCount(o->kf, o->nkf, K_OY) || KfCount(o->kf, o->nkf, K_OSCALE) || KfCount(o->kf, o->nkf, K_OOP)) {
                // anahtar kareli konum/boyut/opaklık: tüm karelerin ve belirme/kaybolma noktalarının birleşimi
                int fr[MAXKF + 4], nf = 0;
                fr[nf++] = 0; fr[nf++] = l - 1;
                if (o->fin && fd > 0) fr[nf++] = fd; if (o->fout && fd > 0) fr[nf++] = l - 1 - fd;
                for (int q = 0; q < o->nkf; q++) { int f = MFr(&w, o->kf[q].t); if (f >= 0 && f < l) fr[nf++] = f; }
                for (int x = 0; x < nf; x++) for (int y = x + 1; y < nf; y++) if (fr[y] < fr[x]) { int t = fr[x]; fr[x] = fr[y]; fr[y] = t; }
                int len = 0, last = -1;
                for (int q = 0; q < nf && len < (int)sizeof rect - 120; q++) {
                    int f = fr[q]; if (f == last || f < 0) continue; last = f;
                    double t = f / w.fps;
                    double sc = KfEval(o->kf, o->nkf, K_OSCALE, t, o->scale), px = KfEval(o->kf, o->nkf, K_OX, t, o->x), py = KfEval(o->kf, o->nkf, K_OY, t, o->y), po = KfEval(o->kf, o->nkf, K_OOP, t, o->op) / 100.0;
                    double hh = (m->w > 0 && m->h > 0) ? sc * w.W / w.H * m->h / m->w : sc * w.W / w.H * 9 / 16;
                    double fa = 1;
                    if (o->fin && fd > 0 && f < fd) fa = (double)f / fd;
                    if (o->fout && fd > 0 && f > l - 1 - fd) fa = (double)(l - 1 - f) / fd;
                    char rr[96]; MPct(rr, px - sc / 2, py - hh / 2, sc, hh, po * fa);
                    len += snprintf(rect + len, sizeof rect - len, "%s%d=%s", len ? ";" : "", f, rr);
                }
            } else if ((o->fin || o->fout) && fd > 0) {
                int n = 0;
                if (o->fin) n += snprintf(rect + n, sizeof rect - n, "0=%s;%d=%s", ra, fd, rb); else n += snprintf(rect + n, sizeof rect - n, "0=%s", rb);
                if (o->fout) n += snprintf(rect + n, sizeof rect - n, ";%d=%s;%d=%s", l - 1 - fd, rb, l - 1, ra);
            } else lstrcpyA(rect, rb);
            MFilterBeg(&w, "affine", a, z);
            MProp(&w, "transition.rect", rect); MPropI(&w, "transition.fill", 1); MPropI(&w, "transition.distort", 0);
            MProp(&w, "transition.valign", "middle"); MProp(&w, "transition.halign", "center"); MProp(&w, "background", "color:#00000000"); MPropI(&w, "transition.threads", 0);
            MFilterEnd(&w);
            if (m->hasAudio && !m->isImage && KfCount(o->kf, o->nkf, K_OVOL)) {
                KfAnim(&w, o->kf, o->nkf, K_OVOL, o->vol * 100, kmDb, l, b, sizeof b); MFilterBeg(&w, "volume", a, z); MProp(&w, "level", b); MFilterEnd(&w);
                MVolume(&w, a, z, 1.0, FALSE, o->fin ? fd : 0, o->fout ? fd : 0);
            } else if (m->hasAudio && !m->isImage) MVolume(&w, a, z, o->vol, FALSE, o->fin ? fd : 0, o->fout ? fd : 0);
            else { MFilterBeg(&w, "volume", a, z); MProp(&w, "level", "-90"); MFilterEnd(&w); }
            MProducerEnd(&w);
        }
        for (int t = 0; t < nt; t++) {
            fprintf(f, " <playlist id=\"O%d\">", t); MPropI(&w, "shotcut:video", 1); snprintf(b, 32, "V%d", ntrk + 1); MProp(&w, "shotcut:name", b); fprintf(f, "\n");
            int ord[MAXO], n = 0; for (int k = 0; k < T.no; k++) if (tk[k] == t) ord[n++] = k;
            for (int x = 0; x < n; x++) for (int y = x + 1; y < n; y++) if (st[ord[y]] < st[ord[x]]) { int q = ord[x]; ord[x] = ord[y]; ord[y] = q; }
            int pos = 0;
            for (int q = 0; q < n; q++) {
                int k = ord[q]; Media *m = &M[T.o[k].m];
                int s0 = MFr(&w, st[k]), l = MFr(&w, du[k]); if (l < 1) l = 1; if (s0 < pos) s0 = pos;
                int a = m->isImage ? 0 : MFr(&w, T.o[k].in);
                MBlank(&w, s0 - pos);
                fprintf(f, "  <entry producer=\"o%d\" in=\"%d\" out=\"%d\"/>\n", k, a, a + l - 1);
                pos = s0 + l;
            }
            fprintf(f, " </playlist>\n");
            snprintf(trk[ntrk++], 16, "O%d", t);
        }
    }
    // ---- yazılar ----
    if (T.nt) {
        fprintf(f, " <producer id=\"txtbg\" in=\"0\" out=\"%d\">", E - 1);
        MPropI(&w, "length", E); MProp(&w, "eof", "pause"); MProp(&w, "resource", "#00000000"); MProp(&w, "mlt_service", "color"); MProp(&w, "mlt_image_format", "rgba"); MPropI(&w, "set.test_audio", 0);
        fprintf(f, "</producer>\n");
        double st[MAXT], du[MAXT]; int tk[MAXT];
        for (int k = 0; k < T.nt; k++) { st[k] = T.t[k].start; du[k] = T.t[k].dur; }
        int nt = MTrk(3, T.nt, st, du, tk);
        int mn = w.W < w.H ? w.W : w.H;
        for (int t = 0; t < nt; t++) {
            fprintf(f, " <playlist id=\"T%d\">", t); MPropI(&w, "shotcut:video", 1); snprintf(b, 32, "Yazı %d", t + 1); MProp(&w, "shotcut:name", b); fprintf(f, "\n");
            int ord[MAXT], n = 0; for (int k = 0; k < T.nt; k++) if (tk[k] == t) ord[n++] = k;
            for (int x = 0; x < n; x++) for (int y = x + 1; y < n; y++) if (st[ord[y]] < st[ord[x]]) { int q = ord[x]; ord[x] = ord[y]; ord[y] = q; }
            int pos = 0;
            for (int q = 0; q < n; q++) {
                TClip *tc = &T.t[ord[q]];
                int s0 = MFr(&w, tc->start), l = MFr(&w, tc->dur); if (l < 1) l = 1; if (s0 < pos) s0 = pos;
                MBlank(&w, s0 - pos);
                fprintf(f, "  <entry producer=\"txtbg\" in=\"0\" out=\"%d\">\n", l - 1);
                int row = tc->pos / 3, col = tc->pos % 3, fs = (int)(mn * tc->size / 100.0 * 0.72);
                // konum: dışa aktarmadaki drawtext ile aynı kenar boşlukları (%5 yanlar, %7 üst, %10 alt)
                double gx = 5, gy = 7, gw = 90, gh = 83;
                int fa = MFr(&w, 0.4); if (fa > l / 2) fa = l / 2;
                char g1[96], g2[96], g3[96];
                MPct(g2, gx, gy, gw, gh, 1);
                if (tc->anim == 1 && fa > 0) { MPct(g1, gx, gy, gw, gh, 0); MPct(g3, gx, gy, gw, gh, 0); snprintf(b, sizeof b, "0=%s;%d=%s;%d=%s;%d=%s", g1, fa, g2, l - 1 - fa, g2, l - 1, g3); }
                else if (tc->anim == 2 && fa > 0) { MPct(g1, gx, gy + 5, gw, gh, 0); MPct(g3, gx, gy, gw, gh, 0); snprintf(b, sizeof b, "0=%s;%d=%s;%d=%s;%d=%s", g1, fa, g2, l - 1 - fa, g2, l - 1, g3); }
                else lstrcpyA(b, g2);
                fprintf(f, "  <filter>"); MProp(&w, "mlt_service", "dynamictext"); MProp(&w, "shotcut:filter", "dynamicText");
                fprintf(f, "<property name=\"argument\">"); XmlEsc(f, tc->text); fprintf(f, "</property>");
                MProp(&w, "geometry", b); MProp(&w, "family", FONTASS[tc->font]); MPropI(&w, "size", fs); MPropI(&w, "weight", FONTBOLD[tc->font] ? 700 : 400);
                snprintf(b, 32, "#ff%06x", COLRGB[tc->color]); MProp(&w, "fgcolour", b);
                MProp(&w, "bgcolour", tc->box ? "#8c000000" : "#00000000"); MProp(&w, "olcolour", "#b3000000"); MPropI(&w, "outline", tc->color == 5 || tc->box ? 0 : 3);
                MProp(&w, "halign", col == 0 ? "left" : col == 1 ? "centre" : "right"); MProp(&w, "valign", row == 0 ? "top" : row == 1 ? "middle" : "bottom");
                MPropI(&w, "pad", tc->box ? fs / 3 + 4 : 0);
                fprintf(f, "</filter>\n  </entry>\n");
                pos = s0 + l;
            }
            fprintf(f, " </playlist>\n");
            snprintf(trk[ntrk++], 16, "T%d", t);
        }
    }
    // ---- müzik ----
    if (T.na) {
        double st[MAXA], du[MAXA]; int tk[MAXA];
        for (int k = 0; k < T.na; k++) { st[k] = T.a[k].start; du[k] = T.a[k].out - T.a[k].in; }
        int nt = MTrk(2, T.na, st, du, tk);
        for (int k = 0; k < T.na; k++) {
            AClip *c = &T.a[k]; Media *m = &M[c->m]; char id[16]; snprintf(id, 16, "a%d", k);
            int a = MFr(&w, c->in), l = MFr(&w, du[k]); if (l < 1) l = 1;
            int plen = MFr(&w, m->dur) + 2; if (a + l > plen) plen = a + l + 1;
            MProducer(&w, id, m, 1, plen);
            double fdd = du[k] / 3 > 2 ? 2 : du[k] / 3;
            MVolume(&w, a, a + l - 1, c->vol, FALSE, c->fin ? MFr(&w, fdd) : 0, c->fout ? MFr(&w, fdd) : 0);
            MProducerEnd(&w);
        }
        for (int t = 0; t < nt; t++) {
            fprintf(f, " <playlist id=\"A%d\">", t); MPropI(&w, "shotcut:audio", 1); snprintf(b, 32, "A%d", t + 1); MProp(&w, "shotcut:name", b); fprintf(f, "\n");
            int ord[MAXA], n = 0; for (int k = 0; k < T.na; k++) if (tk[k] == t) ord[n++] = k;
            for (int x = 0; x < n; x++) for (int y = x + 1; y < n; y++) if (st[ord[y]] < st[ord[x]]) { int q = ord[x]; ord[x] = ord[y]; ord[y] = q; }
            int pos = 0;
            for (int q = 0; q < n; q++) {
                int k = ord[q]; int s0 = MFr(&w, st[k]), l = MFr(&w, du[k]); if (l < 1) l = 1; if (s0 < pos) s0 = pos;
                int a = MFr(&w, T.a[k].in);
                MBlank(&w, s0 - pos);
                fprintf(f, "  <entry producer=\"a%d\" in=\"%d\" out=\"%d\"/>\n", k, a, a + l - 1);
                pos = s0 + l;
            }
            fprintf(f, " </playlist>\n");
            isAudio[ntrk] = 1; snprintf(trk[ntrk++], 16, "A%d", t);
        }
    }
    // ---- ana tractor ----
    fprintf(f, " <tractor id=\"tractor0\" title=\"VideoDownloader\" in=\"0\" out=\"%d\">", E - 1);
    MPropI(&w, "shotcut", 1); MPropI(&w, "shotcut:projectAudioChannels", 2); MPropI(&w, "shotcut:projectFolder", 0); fprintf(f, "\n");
    fprintf(f, "  <track producer=\"background\"/>\n");
    for (int k = 0; k < ntrk; k++) fprintf(f, "  <track producer=\"%s\"%s/>\n", trk[k], isAudio[k] ? " hide=\"video\"" : "");
    for (int k = 0; k < ntrk; k++) {
        fprintf(f, "  <transition>"); MPropI(&w, "a_track", 0); MPropI(&w, "b_track", k + 1); MProp(&w, "mlt_service", "mix"); MPropI(&w, "always_active", 1); MPropI(&w, "sum", 1); fprintf(f, "</transition>\n");
        if (!isAudio[k]) { fprintf(f, "  <transition>"); MPropI(&w, "a_track", 0); MPropI(&w, "b_track", k + 1); MProp(&w, "version", "0.1"); MProp(&w, "mlt_service", "qtblend"); MPropI(&w, "threads", 0); MPropI(&w, "disable", 0); fprintf(f, "</transition>\n"); }
    }
    if (T.loud) { fprintf(f, "  <filter>"); MProp(&w, "mlt_service", "dynamic_loudness"); MPropD(&w, "target_loudness", -14); MPropD(&w, "max_gain", 15); MPropD(&w, "min_gain", -15); fprintf(f, "</filter>\n"); }
    fprintf(f, " </tractor>\n</mlt>\n");
    BOOL ok = !xmlFailed && !ferror(f);
    if (fclose(f)) ok = FALSE;
    if (ok && MoveFileExW(tmp, file, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) return TRUE;
    DeleteFileW(tmp);
    return FALSE;
}
