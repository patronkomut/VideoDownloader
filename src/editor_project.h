// Private to editor.c. Keep project I/O and recovery policy together.
#pragma once

// A partial or unreadable startup project must survive even if a different
// project is opened later in the same session. Named files are independent.
// The startup file is first copied to a Recovery-*.vdproje file. When that copy
// succeeds, autosave continues normally, so the warning is shown only once and
// later edits are restored on the next start. Without a copy the original stays
// protected for the whole session.
static BOOL E_guardAuto, E_partial, E_notice, E_savePending;
static wchar_t E_recovery[MAX_PATH], E_backup[MAX_PATH];

static BOOL WriteProjectLine(HANDLE f, const char *line, int n) {
    DWORD written;
    return n > 0 && n < 8192 && WriteFile(f, line, (DWORD)n, &written, NULL) && written == (DWORD)n;
}

static BOOL SerializeProject(HANDLE f) {
    char line[8192];
    int n;
    // kullanılan medyaları yeniden numarala
    int map[MAXM]; int used = 0;
    for (int i = 0; i < nM; i++) map[i] = -1;
#define USE(mi) if (map[mi] < 0) map[mi] = used++
    for (int i = 0; i < T.nv; i++) USE(T.v[i].m);
    for (int i = 0; i < T.na; i++) USE(T.a[i].m);
    for (int i = 0; i < T.no; i++) USE(T.o[i].m);
    n = snprintf(line, 8192, "VDPROJE\t4\nP\t%d\t%d\t%d\n", T.aspect, T.loud, T.duck); if (!WriteProjectLine(f, line, n)) return FALSE;
    for (int u = 0; u < used; u++) for (int i = 0; i < nM; i++) if (map[i] == u) {
        char *p = ToUtf8(M[i].path); if (!p) return FALSE;
        n = snprintf(line, 8192, "M\t%s\t%.3f\t%d\t%d\t%.3f\t%d\t%d\n", p, M[i].dur, M[i].w, M[i].h, M[i].fps, M[i].hasAudio, M[i].isImage);
        free(p); if (!WriteProjectLine(f, line, n)) return FALSE;
    }
    for (int i = 0; i < T.nv; i++) { VClip *c = &T.v[i];
        n = snprintf(line, 8192, "V\t%d\t%.3f\t%.3f\t%.3f\t%d\t%.3f\t%d\t%d\t%d\t%d\t%d\t%d\t%d\t%d\t%.3f\t%d\t%d\t%d\t%d\t%d\t%d\t%d\t%d\t%d\t%d\t%d\t%d\t%d\t%d\t%d\t%d\n",
                     map[c->m], c->in, c->out, c->vol, c->mute, c->speed, c->rot, c->flip, c->bri, c->con, c->sat, c->fin, c->fout, c->trans, c->tdur,
                     c->fit, c->filter, c->sharp, c->blur, c->vign, c->temp, c->zoom, c->panx, c->pany, c->kb, c->rev, c->denoise, c->zoom2, c->panx2, c->pany2, c->ease);
        if (!WriteProjectLine(f, line, n)) return FALSE; }
    for (int i = 0; i < T.na; i++) { AClip *c = &T.a[i];
        n = snprintf(line, 8192, "A\t%d\t%.3f\t%.3f\t%.3f\t%.3f\t%d\t%d\n", map[c->m], c->in, c->out, c->start, c->vol, c->fin, c->fout);
        if (!WriteProjectLine(f, line, n)) return FALSE; }
    for (int i = 0; i < T.no; i++) { OClip *c = &T.o[i];
        n = snprintf(line, 8192, "O\t%d\t%.3f\t%.3f\t%.3f\t%.3f\t%d\t%d\t%d\t%d\t%d\t%d\t%d\t%d\n", map[c->m], c->in, c->out, c->start, c->vol, c->x, c->y, c->scale, c->op, c->fin, c->fout, c->key, c->ksim);
        if (!WriteProjectLine(f, line, n)) return FALSE; }
    for (int i = 0; i < T.nt; i++) { TClip *c = &T.t[i];
        wchar_t esc[600]; EscText(c->text, esc, 600);
        char *u = ToUtf8(esc); if (!u) return FALSE;
        n = snprintf(line, 8192, "T\t%.3f\t%.3f\t%d\t%d\t%d\t%d\t%d\t%d\t%s\n", c->start, c->dur, c->size, c->color, c->pos, c->box, c->font, c->anim, u);
        free(u); if (!WriteProjectLine(f, line, n)) return FALSE; }
    for (int i = 0; i < T.nmk; i++) { n = snprintf(line, 8192, "K\t%.3f\n", T.mk[i]); if (!WriteProjectLine(f, line, n)) return FALSE; }
    for (int i = 0; i < T.nv; i++) for (int q = 0; q < 4; q++) if (T.v[i].fx[q]) { n = snprintf(line, 8192, "X\t%d\t%d\t%d\t%d\n", i, q, T.v[i].fx[q], T.v[i].fxa[q]); if (!WriteProjectLine(f, line, n)) return FALSE; }
    for (int i = 0; i < T.nv; i++) for (int k = 0; k < T.v[i].nkf; k++) { n = snprintf(line, 8192, "F\t1\t%d\t%d\t%.3f\t%.3f\n", i, T.v[i].kf[k].key, T.v[i].kf[k].t, T.v[i].kf[k].v); if (!WriteProjectLine(f, line, n)) return FALSE; }
    for (int i = 0; i < T.no; i++) for (int k = 0; k < T.o[i].nkf; k++) { n = snprintf(line, 8192, "F\t4\t%d\t%d\t%.3f\t%.3f\n", i, T.o[i].kf[k].key, T.o[i].kf[k].t, T.o[i].kf[k].v); if (!WriteProjectLine(f, line, n)) return FALSE; }
    for (int t = 2; t <= 4; t++) for (int j = 0; j < SpN(t); j++) if (*SpTrk(t, j)) { n = snprintf(line, 8192, "R\t%d\t%d\t%d\n", t, j, *SpTrk(t, j)); if (!WriteProjectLine(f, line, n)) return FALSE; }   // iz numaraları (eski sürümler bu satırı yok sayar)
    return TRUE;
}
#undef USE

// Aynı klasörde tamamlanan dosyayı tek işlemde eski projenin yerine geçir.
static BOOL WriteProject(const wchar_t *path, BOOL replace) {
    wchar_t dir[MAX_PATH], tmp[MAX_PATH], *name = NULL;
    if (!path || !*path) return FALSE;
    DWORD len = GetFullPathNameW(path, MAX_PATH, dir, &name);
    if (!len || len >= MAX_PATH || !name) return FALSE;
    *name = 0;
    if (!GetTempFileNameW(dir, L"vdp", 0, tmp)) return FALSE;
    HANDLE f = CreateFileW(tmp, GENERIC_WRITE, 0, NULL, TRUNCATE_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    BOOL ok = FALSE;
    if (f != INVALID_HANDLE_VALUE) {
        ok = SerializeProject(f) && FlushFileBuffers(f);
        if (!CloseHandle(f)) ok = FALSE;
    }
    if (ok) ok = MoveFileExW(tmp, path, MOVEFILE_WRITE_THROUGH | (replace ? MOVEFILE_REPLACE_EXISTING : 0));
    if (!ok) DeleteFileW(tmp);
    return ok;
}
// Check framing and capacity before changing the live timeline.
static BOOL ProjectFrame(const char *buf, size_t size) {
    if (size < 10 || memchr(buf, 0, size) || memcmp(buf, "VDPROJE\t", 8) ||
        buf[8] < '1' || buf[8] > '4') return FALSE;
    const char *line = buf + 9;
    if (*line == '\r') line++;
    if (*line != '\n' || buf[size-1] != '\n') return FALSE;
    int limits[256] = {0};
    limits['P'] = 1; limits['M'] = MAXM; limits['T'] = MAXT; limits['V'] = MAXV;
    limits['A'] = MAXA; limits['O'] = MAXO; limits['K'] = MAXMK;
    BOOL settings = FALSE;
    for (line++; *line; ) {
        const char *end = strchr(line, '\n');
        if (!end || end-line < 3 || line[1] != '\t') return FALSE;
        unsigned char type = (unsigned char)*line;
        if (strchr("PMTVAOK", type)) {
            if (--limits[type] < 0) return FALSE;
        } else if (!strchr("XFR", type)) return FALSE;
        if (type == 'P') settings = TRUE;
        line = end + 1;
    }
    return buf[8] != '4' || settings;
}

static BOOL ReadProject(const wchar_t *path) {
    char *buf = ReadTextFile(path, 8 * 1024 * 1024);
    if (!buf || !ProjectFrame(buf, strlen(buf))) { free(buf); return FALSE; }
    TL *previous = malloc(sizeof(TL));
    if (!previous) { free(buf); return FALSE; }
    BOOL missing = FALSE;
    int savedMedia = nM;
    *previous = T;
    memset(&T, 0, sizeof(T));
    int map[MAXM]; int nmap = 0, ver = 1;
    // Dosyası silinmiş ya da taşınmış medyanın klipleri atlanır, projenin geri kalanı açılır. Dosyadaki klip sırası ->
    // yüklenen klip (-1: atlandı): efekt, anahtar kare ve iz satırları doğru klibe uygulansın.
    int vmap[MAXV], amap[MAXA], omap[MAXO]; int nvf = 0, naf = 0, nof = 0;
    char *line = buf;
    while (*line) {
        char *nl = strchr(line, '\n'); if (nl) *nl = 0;
        size_t L = strlen(line); if (L && line[L - 1] == '\r') line[L - 1] = 0;
        if (!strncmp(line, "VDPROJE\t", 8)) ver = atoi(line + 8);
        else if (line[0] == 'P' && line[1] == '\t') { if (sscanf(line + 2, "%d\t%d\t%d", &T.aspect, &T.loud, &T.duck) < (ver >= 4 ? 3 : 1)) goto invalid; if (T.aspect < 0 || T.aspect > 5) T.aspect = 0; }
        else if (line[0] == 'M' && line[1] == '\t' && nmap < MAXM) {
            char *t = strchr(line + 2, '\t'); double dur = 0, fps = 0; int w = 0, h = 0, ha = 0, im = 0;
            if (t) {
                *t = 0;
                int fields = sscanf(t + 1, "%lf\t%d\t%d\t%lf\t%d\t%d", &dur, &w, &h, &fps, &ha, &im);
                if ((ver == 4 && fields != 6) || !isfinite(dur) || dur < 0 || !isfinite(fps) ||
                    fps < 0 || w < 0 || h < 0) goto invalid;
            } else if (ver == 4) goto invalid;
            wchar_t *wp = FromUtf8(line + 2);
            if (!wp) goto invalid;
            int idx = -1;
            if (wcslen(wp) < MAX_PATH && FileExists(wp)) { idx = FindMedia(wp); if (idx < 0) { idx = AddMediaRaw(wp, dur, w, h, fps, ha, im || IsImageExt(wp)); } }
            free(wp);
            if (idx < 0) missing = TRUE;
            map[nmap++] = idx;   // -1: dosya yok, bu medyanın klipleri atlanır
        } else if (line[0] == 'V' && line[1] == '\t' && nvf < MAXV) {
            VClip c; memset(&c, 0, sizeof(c)); c.speed = 1; c.tdur = 1; c.zoom = 100; c.zoom2 = 100; c.ease = 1;
            int got = sscanf(line + 2, "%d\t%lf\t%lf\t%lf\t%d\t%lf\t%d\t%d\t%d\t%d\t%d\t%d\t%d\t%d\t%lf\t%d\t%d\t%d\t%d\t%d\t%d\t%d\t%d\t%d\t%d\t%d\t%d\t%d\t%d\t%d\t%d",
                             &c.m, &c.in, &c.out, &c.vol, &c.mute, &c.speed, &c.rot, &c.flip, &c.bri, &c.con, &c.sat, &c.fin, &c.fout, &c.trans, &c.tdur,
                             &c.fit, &c.filter, &c.sharp, &c.blur, &c.vign, &c.temp, &c.zoom, &c.panx, &c.pany, &c.kb, &c.rev, &c.denoise, &c.zoom2, &c.panx2, &c.pany2, &c.ease);
            if (ver < 2) { c.speed = 1; c.rot = c.flip = c.bri = c.con = c.sat = c.fin = c.fout = c.trans = 0; c.tdur = 1; }
            if (ver < 3 || got < 27) { c.fit = c.filter = c.sharp = c.blur = c.vign = c.temp = c.panx = c.pany = c.kb = c.rev = c.denoise = 0; c.zoom = 100; }
            if (got < 31) { c.zoom2 = 100; c.panx2 = c.pany2 = 0; c.ease = 1; if (c.kb == 3) c.kb = 0; }
            if (c.speed <= 0) c.speed = 1; if (c.zoom < 100) c.zoom = 100; if (c.zoom2 < 100) c.zoom2 = 100; if (c.kb < 0 || c.kb > 3) c.kb = 0;
            if (c.trans < 0 || c.trans >= NTRANS) c.trans = 0; if (c.filter < 0 || c.filter >= NFILT) c.filter = 0; if (c.fit < 0 || c.fit > 2) c.fit = 0;
            if (got >= (ver == 4 ? 31 : 5) && isfinite(c.in) && isfinite(c.out) && c.in >= 0 && isfinite(c.tdur) && isfinite(c.speed) && isfinite(c.vol) && c.out > c.in && c.m >= 0 && c.m < nmap) {
                if (map[c.m] >= 0) { c.m = map[c.m]; vmap[nvf++] = T.nv; T.v[T.nv++] = c; } else vmap[nvf++] = -1;
            } else goto invalid;
        } else if (line[0] == 'A' && line[1] == '\t' && naf < MAXA) {
            AClip c; memset(&c, 0, sizeof(c));
            if (sscanf(line + 2, "%d\t%lf\t%lf\t%lf\t%lf\t%d\t%d", &c.m, &c.in, &c.out, &c.start, &c.vol, &c.fin, &c.fout) == 7 && isfinite(c.in) && isfinite(c.out) && c.in >= 0 && c.out > c.in
                && isfinite(c.start) && isfinite(c.vol) && c.m >= 0 && c.m < nmap) {
                if (map[c.m] >= 0) { c.m = map[c.m]; amap[naf++] = T.na; T.a[T.na++] = c; } else amap[naf++] = -1;
            } else goto invalid;
        } else if (line[0] == 'O' && line[1] == '\t' && nof < MAXO) {
            OClip c; memset(&c, 0, sizeof(c)); c.ksim = 25;
            if (sscanf(line + 2, "%d\t%lf\t%lf\t%lf\t%lf\t%d\t%d\t%d\t%d\t%d\t%d\t%d\t%d", &c.m, &c.in, &c.out, &c.start, &c.vol, &c.x, &c.y, &c.scale, &c.op, &c.fin, &c.fout, &c.key, &c.ksim) >= (ver == 4 ? 13 : 11)
                && isfinite(c.in) && isfinite(c.out) && c.in >= 0 && c.out > c.in && isfinite(c.start) && isfinite(c.vol)
                && (c.key >= 0 && c.key <= 2) && (c.ksim >= 1 && c.ksim <= 80)
                && c.m >= 0 && c.m < nmap) {
                if (map[c.m] >= 0) { c.m = map[c.m]; omap[nof++] = T.no; T.o[T.no++] = c; } else omap[nof++] = -1;
            } else goto invalid;
        } else if (line[0] == 'K' && line[1] == '\t' && T.nmk < MAXMK) {
            double mark;
            if (sscanf(line + 2, "%lf", &mark) != 1 || !isfinite(mark) || mark < 0) goto invalid;
            T.mk[T.nmk++] = mark;
        }
        else if (line[0] == 'X' && line[1] == '\t') {   // efekt
            int j = -1, q = -1, fx = 0, a = 0;
            if (sscanf(line + 2, "%d\t%d\t%d\t%d", &j, &q, &fx, &a) == 4 && j >= 0 && j < nvf && q >= 0 && q < 4 && fx > 0 && fx < NFX) {
                if ((j = vmap[j]) >= 0) { T.v[j].fx[q] = fx; T.v[j].fxa[q] = a < 0 ? 0 : a > 100 ? 100 : a; }
            } else goto invalid;
        }
        else if (line[0] == 'F' && line[1] == '\t') {   // anahtar kare
            int ty = 0, j = -1, key = 0; double t = 0, v = 0;
            if (sscanf(line + 2, "%d\t%d\t%d\t%lf\t%lf", &ty, &j, &key, &t, &v) == 5 && KfKey(ty, key) && isfinite(t) && isfinite(v) && t >= 0) {
                if (ty == 1 && j >= 0 && j < nvf) { if ((j = vmap[j]) >= 0) KfSet(T.v[j].kf, &T.v[j].nkf, key, t, v); }
                else if (ty == 4 && j >= 0 && j < nof) { if ((j = omap[j]) >= 0) KfSet(T.o[j].kf, &T.o[j].nkf, key, t, v); }
                else goto invalid;
            } else goto invalid;
        }
        else if (line[0] == 'R' && line[1] == '\t') {   // iz numarası: 2 müzik, 3 yazı, 4 katman (dosyadaki sıraya göre)
            int t = 0, j = -1, r = 0;
            if (sscanf(line + 2, "%d\t%d\t%d", &t, &j, &r) != 3 || t < 2 || t > 4 || j < 0 || r < 0 || r >= MAXTRK) goto invalid;
            if (t == 2) { if (j >= naf) goto invalid; j = amap[j]; }
            else if (t == 4) { if (j >= nof) goto invalid; j = omap[j]; }
            else if (j >= T.nt) goto invalid;
            if (j >= 0) *SpTrk(t, j) = r;
        }
        else if (line[0] == 'T' && line[1] == '\t' && T.nt < MAXT) {
            TClip c; memset(&c, 0, sizeof(c));
            int nf = ver >= 3 ? 8 : 6;
            char *p = line + 2; int fld = 0; char *txt = NULL;
            for (char *q = p; *q; q++) if (*q == '\t') { fld++; if (fld == nf) { txt = q + 1; break; } }
            int ok = txt && (ver >= 3 ? sscanf(p, "%lf\t%lf\t%d\t%d\t%d\t%d\t%d\t%d", &c.start, &c.dur, &c.size, &c.color, &c.pos, &c.box, &c.font, &c.anim) == 8
                                      : sscanf(p, "%lf\t%lf\t%d\t%d\t%d\t%d", &c.start, &c.dur, &c.size, &c.color, &c.pos, &c.box) == 6);
            if (!ok || !isfinite(c.start) || !isfinite(c.dur)) goto invalid;
            if (ok) {
                wchar_t *w = FromUtf8(txt); if (!w) goto invalid; int k = 0;
                for (wchar_t *s = w; *s && k < 250; s++) { if (s[0] == L'\\' && s[1] == L'n') { c.text[k++] = L'\r'; c.text[k++] = L'\n'; s++; } else c.text[k++] = *s; }
                c.text[k] = 0; free(w);
                if (ver < 3) c.pos = c.pos == 0 ? 1 : c.pos == 1 ? 4 : 7;
                if (c.color < 0 || c.color > 5) c.color = 0; if (c.pos < 0 || c.pos > 8) c.pos = 7; if (c.size < 2) c.size = 7;
                if (c.font < 0 || c.font >= NFONT) c.font = 0; if (c.anim < 0 || c.anim > 2) c.anim = 0;
                T.t[T.nt++] = c;
            }
        }
        if (!nl) break;
        line = nl + 1;
    }
    E_partial = missing;
    if (missing && !lstrcmpiW(path, E_proj)) E_guardAuto = TRUE;
    E_notice = missing;
    E_recovery[0] = E_backup[0] = 0;
    E_savePending = FALSE;
    free(previous); free(buf);
    for (int i = savedMedia; i < nM; i++) Analyze(i);
    NormTracks();
    return TRUE;
invalid:
    nM = savedMedia;
    T = *previous;
    free(previous); free(buf);
    return FALSE;
}
// Create the first recovery file without replacing any existing file. All
// subsequent edits to this project update the same file atomically.
static BOOL SaveRecovery(void) {
    if (E_recovery[0]) return WriteProject(E_recovery, TRUE);
    if (!g_dirE[0] || wcslen(g_dirE) + 48 >= MAX_PATH) return FALSE;
    SYSTEMTIME t;
    GetLocalTime(&t);
    wchar_t path[MAX_PATH];
    for (int k = 0; k < 100; ++k) {
        wsprintfW(path, L"%s\\Recovery-%04d%02d%02d-%02d%02d%02d-%02d.vdproje",
                  g_dirE, t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond, k);
        if (FileExists(path)) continue;
        if (!WriteProject(path, FALSE)) return FALSE;
        lstrcpynW(E_recovery, path, MAX_PATH);
        return TRUE;
    }
    return FALSE;
}

static void AutoSave(void) {
    if (!E_savePending) return;
    BOOL ok = (E_guardAuto || E_partial) ? SaveRecovery() : WriteProject(E_proj, TRUE);
    if (ok) E_savePending = FALSE;
    else SetStatusText(TR(L"Proje dosyası yazılamadı."));
}

// Copy the startup file without replacing any existing file.
static BOOL BackupStartupProject(void) {
    E_backup[0] = 0;
    if (!g_dirE[0] || wcslen(g_dirE) + 48 >= MAX_PATH) return FALSE;
    SHCreateDirectoryExW(NULL, g_dirE, NULL);
    SYSTEMTIME t;
    GetLocalTime(&t);
    wchar_t path[MAX_PATH];
    for (int k = 0; k < 100; ++k) {
        wsprintfW(path, L"%s\\Recovery-%04d%02d%02d-%02d%02d%02d-%02d.vdproje",
                  g_dirE, t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond, k);
        if (CopyFileW(E_proj, path, TRUE)) { lstrcpynW(E_backup, path, MAX_PATH); return TRUE; }
        DWORD code = GetLastError();
        if (code != ERROR_FILE_EXISTS && code != ERROR_ALREADY_EXISTS) return FALSE;
    }
    return FALSE;
}

static void RestoreProject(void) {
    if (!E_proj[0]) return;
    DWORD attr = GetFileAttributesW(E_proj);
    if (attr == INVALID_FILE_ATTRIBUTES && GetLastError() == ERROR_FILE_NOT_FOUND) return;
    BOOL loaded = ReadProject(E_proj);
    E_guardAuto = !loaded || E_partial;
    E_notice = E_guardAuto;
    if (E_guardAuto && BackupStartupProject()) {
        // The complete original is safe in the copy: keep only the available clips from now on.
        E_guardAuto = E_partial = FALSE;
        E_savePending = TRUE;
        AutoSave();
    }
}

static void ProjectNotice(void) {
    if (!E_notice) return;
    E_notice = FALSE;
#ifdef VD_TEST
    if (E_backup[0]) {
        char line[MAX_PATH * 3 + 32], *path = ToUtf8(E_backup);
        snprintf(line, sizeof line, "PROJECT backup %s", path ? path : "?");
        free(path);
        TestLog(line);
    } else TestLog("PROJECT protected");
#else
    wchar_t message[MAX_PATH + 512];
    if (E_backup[0])
        _snwprintf(message, MAX_PATH + 511, TR(L"Önceki proje tam olarak açılamadı (kullandığı dosyalardan bazıları silinmiş ya da taşınmış olabilir). Projenin eksiksiz bir kopyası şuraya kaydedildi:\n%ls\n\nDosyalar yerine gelince bu kopyayı Proje > Proje aç... ile açabilirsin."), E_backup);
    else
        _snwprintf(message, MAX_PATH + 511, TR(L"Proje tam yüklenemedi. Asıl dosya korunuyor. Kaydetmek için yeni bir ad seçin. Eksik dosyaları geri getirip projeyi yeniden açın. Düzenlemeleriniz bu klasörde ayrı bir Recovery-*.vdproje dosyasına kaydedilir.\n%ls"), g_dirE);
    message[MAX_PATH + 511] = 0;
    Msg(NULL, message, MB_ICONWARNING);
#endif
    E_backup[0] = 0;
}
