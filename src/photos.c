// Görseller: each album is a normal directory. No database or cloud copy.
#include "images.h"
#include "ui.h"
#include <commctrl.h>
#include <commdlg.h>

enum { P_ALBUMS=7400, P_FILES, P_VIEW, P_IMPORT, P_CAPTURE, P_NEW, P_SAVE, P_MORE, P_ZOOM, P_EXPAND, P_END };
#define CTRL(id) controls[(id)-P_ALBUMS]
#define ALBUMS CTRL(P_ALBUMS)
#define FILES CTRL(P_FILES)
#define VIEW CTRL(P_VIEW)
static HWND controls[P_END-P_ALBUMS];
static wchar_t root[MAX_PATH], shots[MAX_PATH], imports[MAX_PATH], current[MAX_PATH];
static BOOL shown, expanded;
static wchar_t previous[MAX_PATH];
typedef struct {
    wchar_t path[MAX_PATH], preview[MAX_PATH];
    ULONGLONG time, bytes;
    int count;
    BOOL tried;
    Picture thumb;
} Entry;
typedef struct { Entry *v; int count, cap; } Collection;
static Collection albums, files;
static int item = -1, album = -1;
static UINT generation;
static Picture image;
static BOOL loading, imageTried;
static double zoom;
static int panX, panY;
static POINT drag;
static const wchar_t *Leaf(const wchar_t *p) {
    const wchar_t *bs = wcsrchr(p,L'\\');
    return bs ? bs+1 : p;
}
static BOOL ChildPath(wchar_t *out, const wchar_t *dir, const wchar_t *file) {
    if (!dir[0] || !*file || wcspbrk(file,L"/\\:") ||
        (file[0]==L'.' && !PictureSupported(file)) ||
        wcslen(dir)+wcslen(file)+2 > MAX_PATH) return FALSE;
    PathJoin(out,dir,file);
    return TRUE;
}
static BOOL AlbumFolder(const wchar_t *p) {
    DWORD a = GetFileAttributesW(p);
    return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY) && !(a & FILE_ATTRIBUTE_REPARSE_POINT);
}
static void ReleasePicture(Picture *p) {
    if (p->bitmap) DeleteObject(p->bitmap);
    *p = (Picture){0};
}
static void Clear(Collection *c) {
    for (int i=0; i<c->count; i++) ReleasePicture(&c->v[i].thumb);
    free(c->v); *c = (Collection){0};
}
static Entry *Add(Collection *c) {
    if (c->count == c->cap) {
        int cap = c->cap ? 2*c->cap : 32;
        Entry *v = realloc(c->v,cap*sizeof(*v));
        if (!v) return NULL;
        c->v=v; c->cap=cap;
    }
    Entry *e=&c->v[c->count++]; *e=(Entry){0}; return e;
}
static int Newest(const void *a, const void *b) {
    const Entry *x=a, *y=b;
    if (x->time != y->time) return x->time > y->time ? -1 : 1;
    return lstrcmpiW(x->path,y->path);
}
static int AlbumOrder(const void *a, const void *b) {
    const Entry *x=a, *y=b;
    int i = !_wcsicmp(x->path,shots) ? 0 : !_wcsicmp(x->path,imports) ? 1 : 2;
    int j = !_wcsicmp(y->path,shots) ? 0 : !_wcsicmp(y->path,imports) ? 1 : 2;
    return i==j ? lstrcmpiW(x->path,y->path) : i-j;
}
static void ScanFiles(Entry *folder, Collection *dest) {
    wchar_t pat[MAX_PATH], path[MAX_PATH];
    if (!AlbumFolder(folder->path) || !ChildPath(pat,folder->path,L"*")) return;
    WIN32_FIND_DATAW fd;
    HANDLE h=FindFirstFileW(pat,&fd);
    if (h==INVALID_HANDLE_VALUE) return;
    do {
        if (fd.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_REPARSE_POINT|FILE_ATTRIBUTE_HIDDEN) ||
            !PictureSupported(fd.cFileName) || !ChildPath(path,folder->path,fd.cFileName)) continue;
        ULONGLONG date = ((ULONGLONG)fd.ftLastWriteTime.dwHighDateTime << 32) | fd.ftLastWriteTime.dwLowDateTime;
        if (!folder->count || date>folder->time) { wcscpy(folder->preview,path); folder->time=date; }
        folder->count++;
        if (dest) {
            Entry *e=Add(dest); if (!e) break;
            wcscpy(e->path,path); wcscpy(e->preview,path);
            e->time=date; e->bytes=((ULONGLONG)fd.nFileSizeHigh<<32) | fd.nFileSizeLow;
        }
    } while (FindNextFileW(h,&fd));
    FindClose(h);
}

typedef struct {
    UINT generation;
    int list, index;
    wchar_t path[MAX_PATH];
    Picture pic;
} Decode;
static DWORD WINAPI DecodeOne(void *param) {
    Decode *d=param;
    HRESULT hr=CoInitializeEx(NULL,COINIT_MULTITHREADED);
    if (SUCCEEDED(hr)) {
        int max=d->list==P_VIEW ? PIC_MAX_EDGE : 240;
        PictureLoad(d->path,max,max,&d->pic);
        CoUninitialize();
    }
    if (!PostMessageW(g_hwnd,WM_PIC_READY,0,(LPARAM)d)) { ReleasePicture(&d->pic); free(d); }
    return 0;
}
static void QueueDecode(int list,int idx,const wchar_t *path) {
    if (loading || !shown || !path[0]) return;
    Decode *d=calloc(1,sizeof(*d)); if (!d) return;
    d->generation=generation; d->index=idx; d->list=list; wcscpy(d->path,path);
    if (QueueUserWorkItem(DecodeOne,d,WT_EXECUTEDEFAULT)) loading=TRUE;
    else free(d);
}
// Only a single decode runs at once. A click always takes priority over thumbnails.
static void Pump(void) {
    if (loading || !shown) return;
    if (item>=0 && !imageTried) { QueueDecode(P_VIEW,item,files.v[item].path); return; }
    if (expanded) return;
    for (int id=P_ALBUMS; id<=P_FILES; id++) {
        Collection *c=id==P_ALBUMS ? &albums : &files;
        int top=(int)SendMessageW(CTRL(id),LB_GETTOPINDEX,0,0);
        if (top<0) continue;
        RECT r; GetClientRect(CTRL(id),&r);
        int rows=r.bottom/max(1,(int)SendMessageW(CTRL(id),LB_GETITEMHEIGHT,0,0))+2;
        for (int i=top; i<c->count && i<top+rows; i++) {
            Entry *e=&c->v[i];
            if (!e->tried && e->preview[0]) { QueueDecode(id,i,e->preview); return; }
        }
    }
}
void PhotosThumbnail(LPARAM result) {
    Decode *d=(Decode *)result;
    loading=FALSE;
    if (shown && d->generation==generation) {
        if (d->list==P_VIEW) {
            image=d->pic; imageTried=TRUE;
            if (image.bitmap && image.height>image.width*2) zoom=-1; // fit width for pages
            TestLog(image.bitmap ? "PHOTO preview" : "PHOTO unreadable");
        } else {
            Collection *c=d->list==P_ALBUMS ? &albums : &files;
            Entry *e=&c->v[d->index]; e->thumb=d->pic; e->tried=TRUE;
            for (int i=0;i<c->count;i++) if (abs(i-d->index)>64 && c->v[i].thumb.bitmap) {
                ReleasePicture(&c->v[i].thumb); c->v[i].tried=FALSE;
            }
        }
        InvalidateRect(CTRL(d->list),NULL,FALSE);
    } else ReleasePicture(&d->pic);
    free(d);
    Pump();
}
static BOOL ActionVisible(int id) { return item>=0 || id<P_SAVE || id==P_MORE || (id==P_EXPAND && expanded); }   // seçili resim yokken resim düğmeleri gizli
static void SelectImage(int idx) {
    generation++; ReleasePicture(&image);
    item=idx>=0 && idx<files.count ? idx : -1;
    imageTried=FALSE; zoom=0; panX=panY=0;
    for(int id=P_SAVE;id<=P_EXPAND;id++)
        ShowWindow(CTRL(id),shown && ActionVisible(id)?SW_SHOW:SW_HIDE);
    if (item>=0) SendMessageW(FILES,LB_SETCURSEL,item,0);
    InvalidateRect(VIEW,NULL,FALSE); InvalidateRect(g_hwnd,NULL,FALSE);
    Pump();
}
static const wchar_t *AlbumLabel(const wchar_t *path) {
    if (!_wcsicmp(path,shots)) return TR(L"Ekran görüntüleri");
    if (!_wcsicmp(path,imports)) return TR(L"İçe aktarılanlar");
    return Leaf(path);
}
static void Refresh(const wchar_t *select) {
    wchar_t keep[MAX_PATH]=L"";
    if (select) lstrcpynW(keep,select,MAX_PATH);
    generation++;
    SendMessageW(ALBUMS,LB_RESETCONTENT,0,0); SendMessageW(FILES,LB_RESETCONTENT,0,0);
    Clear(&albums); Clear(&files);
    album=item=-1;
    wchar_t pat[MAX_PATH],dir[MAX_PATH];
    if (AlbumFolder(root) && ChildPath(pat,root,L"*")) {
        WIN32_FIND_DATAW fd; HANDLE h=FindFirstFileW(pat,&fd);
        if (h!=INVALID_HANDLE_VALUE) {
            do {
                if (fd.cFileName[0]==L'.' || !(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) ||
                    (fd.dwFileAttributes & (FILE_ATTRIBUTE_HIDDEN|FILE_ATTRIBUTE_REPARSE_POINT)) ||
                    !ChildPath(dir,root,fd.cFileName)) continue;
                Entry *e=Add(&albums); if (!e) break;
                wcscpy(e->path,dir);
            } while (FindNextFileW(h,&fd));
            FindClose(h);
        }
    }
    if (albums.count) {
        qsort(albums.v,albums.count,sizeof(Entry),AlbumOrder);
        album=0;
        for (int i=0;i<albums.count;i++) if (!_wcsicmp(current,albums.v[i].path)) album=i;
        wcscpy(current,albums.v[album].path);
    }
    for (int i=0;i<albums.count;i++) {
        Entry *e=&albums.v[i];
        ScanFiles(e,i==album?&files:NULL);
        SendMessageW(ALBUMS,LB_ADDSTRING,0,(LPARAM)AlbumLabel(e->path));
    }
    if (album>=0) SendMessageW(ALBUMS,LB_SETCURSEL,album,0);
    if (files.count) qsort(files.v,files.count,sizeof(Entry),Newest);
    int idx=0;
    for (int i=0;i<files.count;i++) {
        SendMessageW(FILES,LB_ADDSTRING,0,(LPARAM)Leaf(files.v[i].path));
        if (!_wcsicmp(keep,files.v[i].path)) idx=i;
    }
    if (!files.count && expanded) {
        expanded=FALSE;
        BtnOn(CTRL(P_EXPAND),FALSE);
        RECT r; GetClientRect(g_hwnd,&r); PhotosLayout(r.right,r.bottom);
        ShowWindow(ALBUMS,SW_SHOW); ShowWindow(FILES,SW_SHOW);
    }
    SelectImage(idx);
}
static void Text(HDC dc,RECT r,const wchar_t *s,HFONT f,COLORREF color,UINT align) {
    SelectObject(dc,f); SetTextColor(dc,color); SetBkMode(dc,TRANSPARENT);
    DrawTextW(dc,s,-1,&r,align|DT_SINGLELINE|DT_VCENTER|DT_END_ELLIPSIS|DT_NOPREFIX);
}
static void Blit(HDC dc,Picture *p,int x,int y,int w,int h) {
    HDC src=CreateCompatibleDC(dc);
    HGDIOBJ old=SelectObject(src,p->bitmap);
    BLENDFUNCTION blend={AC_SRC_OVER,0,255,AC_SRC_ALPHA};
    AlphaBlend(dc,x,y,w,h,src,0,0,p->width,p->height,blend);
    SelectObject(src,old); DeleteDC(src);
}
static double Scale(RECT r) {
    if (!image.bitmap) return 1;
    if (zoom>0) return zoom;
    double fit=(double)max(1,r.right-S(24))/image.width;
    return zoom<0 ? fmin(8,fit) : fmin(1,fmin(fit,(double)max(1,r.bottom-S(64))/image.height));
}
static void DrawView(HDC dc,RECT r) {
    FillRectC(dc,&r,C_HEAD);
    if (item<0 || !image.bitmap) {
        const wchar_t *hint=item<0 ? TR(L"Fotoğrafları buraya sürükle") :
            imageTried ? TR(L"Bu resim okunamadı.") : TR(L"Hazırlanıyor, lütfen bekleyin...");
        Text(dc,r,hint,g_fNorm,C_GRAY,DT_CENTER);
        return;
    }
    double k=Scale(r);
    int w=max(1,(int)(image.width*k)),h=max(1,(int)(image.height*k));
    int area=r.bottom-S(40);
    panX=min(max(0,panX),max(0,w-r.right));
    panY=min(max(0,panY),max(0,h-area));
    int x=w<r.right?(r.right-w)/2:-panX, y=h<area?(area-h)/2:-panY;
    Blit(dc,&image,x,y,w,h);
    RECT foot={0,area,r.right,r.bottom}; FillRectC(dc,&foot,C_PANEL);
    wchar_t details[100]; swprintf(details,100,L"%d × %d   ·   %.0f%%",image.width,image.height,k*100);
    RECT name=foot; name.left+=S(12); name.right-=S(180);
    Text(dc,name,Leaf(files.v[item].path),g_fSemi,C_WHITE,DT_LEFT);
    foot.right-=S(12); Text(dc,foot,details,g_fSmall,C_GRAY,DT_RIGHT);
}
BOOL PhotosMeasure(MEASUREITEMSTRUCT *d) {
    if (d->CtlID!=P_ALBUMS && d->CtlID!=P_FILES) return FALSE;
    d->itemHeight=S(76);
    return TRUE;
}
BOOL PhotosDraw(DRAWITEMSTRUCT *d) {
    int id=d->CtlID;
    if (id<P_ALBUMS || id>P_VIEW) return FALSE;
    HDC dc=d->hDC; RECT r=d->rcItem;
    if (id==P_VIEW) { DrawView(dc,r); return TRUE; }
    Collection *c=id==P_ALBUMS ? &albums : &files;
    FillRectC(dc,&r,C_ROW);
    if (d->itemID >= (UINT)c->count) return TRUE;
    Entry *e=&c->v[d->itemID]; BOOL sel=d->itemState & ODS_SELECTED;
    InflateRect(&r,-S(4),-S(3));
    if (sel) {
        FillRound(dc,&r,C_SELBG,S(8));
        RECT bar=r; bar.right=bar.left+S(3); InflateRect(&bar,0,-S(10)); FillRectC(dc,&bar,C_GREEN);
    }
    RECT cover={r.left+S(10),r.top+S(6),r.left+S(id==P_ALBUMS?64:94),r.bottom-S(6)};
    FillRound(dc,&cover,C_HEAD,S(6));
    Picture *p=&e->thumb;
    if (p->bitmap) {
        int w=cover.right-cover.left,h=cover.bottom-cover.top;
        double k=fmin((double)w/p->width,(double)h/p->height);
        int tw=max(1,(int)(p->width*k)),th=max(1,(int)(p->height*k));
        Blit(dc,p,cover.left+(w-tw)/2,cover.top+(h-th)/2,tw,th);
    } else DrawGlyph(dc,&cover,id==P_ALBUMS?0xE8B7:0xEB9F,sel?C_GREEN:C_GRAY,g_fIconBig);
    r.left=cover.right+S(10); r.right-=S(8);
    RECT line=r; line.bottom=(r.top+r.bottom)/2+S(2); line.top+=S(4);
    Text(dc,line,id==P_ALBUMS?AlbumLabel(e->path):Leaf(e->path),g_fSemi,C_WHITE,DT_LEFT);
    line.top=line.bottom; line.bottom=r.bottom-S(4);
    wchar_t info[100];
    if (id==P_ALBUMS) swprintf(info,100,L"%d",e->count);
    else {
        wchar_t size[48]; FmtSize(e->bytes,size);
        FILETIME ft={(DWORD)e->time,(DWORD)(e->time>>32)},local; SYSTEMTIME date={0};
        if (FileTimeToLocalFileTime(&ft,&local)) FileTimeToSystemTime(&local,&date);
        swprintf(info,100,L"%ls   ·   %02d.%02d.%04d",size,date.wDay,date.wMonth,date.wYear);
    }
    Text(dc,line,info,g_fSmall,C_GRAY,DT_LEFT);
    if (shown && !loading && !e->tried && e->preview[0]) Pump();
    return TRUE;
}

static BOOL EnsureFolders(void) {
    if (!root[0] || !shots[0] || !imports[0]) return FALSE;
    SHCreateDirectoryExW(NULL,root,NULL);
    if (!AlbumFolder(root)) return FALSE;
    CreateDirectoryW(shots,NULL); CreateDirectoryW(imports,NULL);
    return AlbumFolder(shots) && AlbumFolder(imports);
}
static BOOL ImportOne(const wchar_t *source,const wchar_t *dir,wchar_t *result) {
    wchar_t dst[MAX_PATH];
    if (!AlbumFolder(dir) || !PictureNextPath(dir,Leaf(source),dst)) return FALSE;
    Picture check;
    if (!PictureLoad(source,32,32,&check)) return FALSE;
    ReleasePicture(&check);
    if (!PictureCopy(source,dst,FALSE)) return FALSE;
    wcscpy(result,dst);
    return TRUE;
}
static const wchar_t *ImportTarget(void) {
    return current[0] && _wcsicmp(current,shots) ? current : imports;
}
static void AfterImport(const wchar_t *last,int failures) {
    if (*last) { if (ImportTarget()!=current) wcscpy(current,imports); Refresh(last); SetStatusText(last); }
    if (failures) Msg(NULL,TR(L"Bazı görseller eklenemedi. Dosya biçimini ve klasörü kontrol et."),MB_ICONWARNING);
}
static void Import(void) {
    wchar_t *buf=calloc(65536,sizeof(*buf)); if (!buf) return;
    OPENFILENAMEW of={sizeof(of)};
    of.hwndOwner=g_hwnd; of.lpstrFile=buf; of.nMaxFile=65536;
    of.lpstrTitle=TR(L"Fotoğraf ekle");
    of.lpstrFilter=L"PNG, JPG, GIF, BMP, TIFF, WebP\0*.png;*.jpg;*.jpeg;*.gif;*.bmp;*.tif;*.tiff;*.webp\0";
    of.Flags=OFN_EXPLORER|OFN_ALLOWMULTISELECT|OFN_FILEMUSTEXIST|OFN_NOCHANGEDIR;
    if (GetOpenFileNameW(&of)) {
        wchar_t last[MAX_PATH]=L"", src[MAX_PATH];
        int failed=0;
        SetCursor(LoadCursor(NULL,IDC_WAIT));
        wchar_t *p=buf+wcslen(buf)+1;
        if (!*p) failed=wcslen(buf)>=MAX_PATH || !ImportOne(buf,ImportTarget(),last);
        else while (*p) {
            if (!ChildPath(src,buf,p) || !ImportOne(src,ImportTarget(),last)) failed++;
            p+=wcslen(p)+1;
        }
        SetCursor(LoadCursor(NULL,IDC_ARROW));
        AfterImport(last,failed);
    }
    free(buf);
}
void PhotosDrop(HDROP drop) {
    wchar_t src[MAX_PATH],last[MAX_PATH]=L"";
    int failed=0;
    UINT n=DragQueryFileW(drop,0xffffffff,NULL,0);
    for (UINT i=0; i<n; ++i) {
        if (DragQueryFileW(drop,i,NULL,0)>=MAX_PATH || !DragQueryFileW(drop,i,src,MAX_PATH) ||
            !ImportOne(src,ImportTarget(),last)) failed++;
    }
    DragFinish(drop); AfterImport(last,failed);
}

static BOOL MakeAlbum(const wchar_t *name) {
    wchar_t path[MAX_PATH];
    if (!AlbumFolder(root) || name[0]==L'.' || !ChildPath(path,root,name) || wcslen(path)>MAX_PATH-24 ||
        !CreateDirectoryW(path,NULL)) return FALSE;
    wcscpy(current,path); Refresh(NULL);
    return TRUE;
}
static void Rename(BOOL folder) {
    if (album<0 || (!folder && item<0)) return;
    wchar_t old[MAX_PATH],stem[MAX_PATH],name[MAX_PATH],dst[MAX_PATH];
    wcscpy(old,folder?current:files.v[item].path);
    if (folder && (!_wcsicmp(old,shots) || !_wcsicmp(old,imports))) return;
    wcscpy(stem,Leaf(old));
    const wchar_t *ext=folder?L"":wcsrchr(old,L'.');
    if (!folder) *wcsrchr(stem,L'.')=0;
    if (!AskName(NULL,TR(L"Yeni ad:"),stem,name) || !wcscmp(name,stem)) return;
    if (wcslen(name)+wcslen(ext)>=MAX_PATH) { Msg(NULL,TR(L"Bu ad çok uzun."),MB_ICONWARNING); return; }
    wcscat(name,ext);
    if (!ChildPath(dst,folder?root:current,name) || (folder && wcslen(dst)>MAX_PATH-24) || !MoveFileW(old,dst)) {
        Msg(NULL,TR(L"Yeniden adlandırılamadı."),MB_ICONWARNING); return;
    }
    if (folder) wcscpy(current,dst);
    Refresh(folder?NULL:dst);
}
static void RemovePhoto(void) {
    if (item<0) return;
    wchar_t path[MAX_PATH+1]={0}, q[600]; wcscpy(path,files.v[item].path);
    swprintf(q,600,L"%ls\n\n%ls",Leaf(path),TR(L"Seçilen 1 öğe geri dönüşüm kutusuna taşınsın mı?"));
    if (Msg(NULL,q,MB_YESNO|MB_ICONQUESTION|MB_DEFBUTTON2)!=IDYES) return;
    SHFILEOPSTRUCTW op={0}; op.hwnd=g_hwnd; op.wFunc=FO_DELETE; op.pFrom=path;
    op.fFlags=FOF_ALLOWUNDO|FOF_NOCONFIRMATION|FOF_SILENT;
    if (SHFileOperationW(&op) || op.fAnyOperationsAborted) Msg(NULL,TR(L"Bazı öğeler silinemedi."),MB_ICONWARNING);
    Refresh(NULL);
}
static void Expand(void) {
    expanded=!expanded;
    ShowWindow(ALBUMS,expanded?SW_HIDE:SW_SHOW); ShowWindow(FILES,expanded?SW_HIDE:SW_SHOW);
    BtnOn(CTRL(P_EXPAND),expanded);
    RECT r; GetClientRect(g_hwnd,&r); PhotosLayout(r.right,r.bottom);
    SetFocus(VIEW); InvalidateRect(g_hwnd,NULL,FALSE); Pump();
}
static void SaveSelected(void) {
    if (item<0) return;
    wchar_t path[MAX_PATH]; wcscpy(path,files.v[item].path);
    PictureSaveAs(g_hwnd,path);
}
static void Menu(BOOL folder, POINT pt) {
    HMENU m=CreatePopupMenu();
    if (!folder && item>=0) {
        AppendMenuW(m,MF_STRING,1,TR(L"Bu resmi farklı kaydet"));
        AppendMenuW(m,MF_STRING,2,TR(L"Yeniden adlandır...\tF2"));
        HMENU targets=CreatePopupMenu();
        int n=0;
        for (int i=0;i<albums.count;i++) if (i!=album && _wcsicmp(albums.v[i].path,shots)) {
            AppendMenuW(targets,MF_STRING,100+i,MenuEsc(AlbumLabel(albums.v[i].path))); n++;
        }
        if (n) AppendMenuW(m,MF_POPUP,(UINT_PTR)targets,TR(L"Albüme kopyala")); else DestroyMenu(targets);
        AppendMenuW(m,MF_STRING,3,TR(L"Sil..."));
        AppendMenuW(m,MF_SEPARATOR,0,NULL);
    }
    if (album>=0 && _wcsicmp(current,shots) && _wcsicmp(current,imports)) {
        AppendMenuW(m,MF_STRING,4,TR(L"Albümü yeniden adlandır"));
        if (!files.count) AppendMenuW(m,MF_STRING,7,TR(L"Boş albümü kaldır"));
    }
    AppendMenuW(m,MF_STRING,5,TR(L"Klasörü aç"));
    AppendMenuW(m,MF_STRING,6,TR(L"Yenile"));
    int c=TrackPopupMenu(m,TPM_RETURNCMD|TPM_RIGHTBUTTON,pt.x,pt.y,0,g_hwnd,NULL);
    DestroyMenu(m);
    switch(c) {
    case 1: SaveSelected(); break;
    case 2: case 4: Rename(c==4); break;
    case 3: RemovePhoto(); break;
    case 5: if (AlbumFolder(current)) ShellExecuteW(g_hwnd,L"open",current,NULL,NULL,SW_SHOWNORMAL); break;
    case 6: Refresh(item>=0?files.v[item].path:NULL); break;
    case 7:
        if (!RemoveDirectoryW(current)) Msg(NULL,TR(L"Bazı öğeler silinemedi."),MB_ICONWARNING);
        Refresh(NULL); break;
    default:
        if (c>=100 && c-100<albums.count && item>=0) {
            wchar_t last[MAX_PATH];
            if (ImportOne(files.v[item].path,albums.v[c-100].path,last)) {
                wcscpy(current,albums.v[c-100].path); Refresh(last); SetStatusText(last);
            } else Msg(NULL,TR(L"Dosya yazılamadı."),MB_ICONWARNING);
        }
    }
}
static void ChangeZoom(int direction) {
    if (!image.bitmap) return;
    RECT r; GetClientRect(VIEW,&r);
    double old=Scale(r);
    zoom=direction ? fmin(8.0,fmax(0.01,old*(direction>0?1.25:0.8))) : zoom==0?-1:zoom<0?1:0;
    double next=Scale(r),ratio=next/old;
    // Centered images have letterboxing, which isn't part of the image.
    int w=r.right,h=max(1,r.bottom-S(40));
    double centerX=image.width*old<w ? image.width*old/2 : panX+w/2.0;
    double centerY=image.height*old<h ? image.height*old/2 : panY+h/2.0;
    panX=direction?(int)fmax(0,centerX*ratio-w/2.0):0;
    panY=direction?(int)fmax(0,centerY*ratio-h/2.0):0;
    InvalidateRect(VIEW,NULL,FALSE);
}
static LRESULT CALLBACK PaneProc(HWND h,UINT m,WPARAM w,LPARAM l,UINT_PTR id,DWORD_PTR data) {
    (void)data;
    if (m==WM_CONTEXTMENU) {
        POINT pt={GET_X_LPARAM(l),GET_Y_LPARAM(l)};
        if (pt.x==-1 && pt.y==-1) { pt.x=pt.y=10; ClientToScreen(h,&pt); }
        else if (h!=VIEW) {
            POINT p=pt; ScreenToClient(h,&p);
            LRESULT hit=SendMessageW(h,LB_ITEMFROMPOINT,0,MAKELPARAM(p.x,p.y));
            RECT row;
            if (HIWORD(hit) || SendMessageW(h,LB_GETITEMRECT,LOWORD(hit),(LPARAM)&row)==LB_ERR ||
                !PtInRect(&row,p)) return 0;
            SendMessageW(h,LB_SETCURSEL,LOWORD(hit),0);
            PhotosCommand((int)id,LBN_SELCHANGE);
        }
        Menu(h==ALBUMS,pt); return 0;
    }
    if (h==VIEW) {
        if (m==WM_LBUTTONDBLCLK && item>=0) { Expand(); return 0; }
        if (m==WM_MOUSEWHEEL) {
            int d=GET_WHEEL_DELTA_WPARAM(w);
            if (w & MK_CONTROL) ChangeZoom(d);
            else { panY-=d*S(90)/WHEEL_DELTA; InvalidateRect(h,NULL,FALSE); }
            return 0;
        }
        if (m==WM_LBUTTONDOWN) { SetFocus(h); SetCapture(h); GetCursorPos(&drag); return 0; }
        if (m==WM_LBUTTONUP && GetCapture()==h) { ReleaseCapture(); return 0; }
        if (m==WM_MOUSEMOVE && GetCapture()==h) {
            POINT p; GetCursorPos(&p); panX+=drag.x-p.x; panY+=drag.y-p.y; drag=p;
            InvalidateRect(h,NULL,FALSE); return 0;
        }
    }
    return DefSubclassProc(h,m,w,l);
}
BOOL PhotosKey(MSG *msg) {
    if (!shown || msg->message!=WM_KEYDOWN || !IsWindowEnabled(g_hwnd)) return FALSE;
    HWND h=msg->hwnd;
    if (h!=g_hwnd && !IsChild(g_hwnd,h)) return FALSE;
    switch (msg->wParam) {
    case 'S': if (GetKeyState(VK_CONTROL)>=0) return FALSE; SaveSelected(); break;
    case VK_F2: Rename(h==ALBUMS); break;
    case VK_F5: Refresh(item>=0?files.v[item].path:NULL); break;
    case VK_DELETE: if(h!=ALBUMS) RemovePhoto(); break;
    case VK_ESCAPE: if (!expanded) return FALSE; Expand(); break;
    case VK_RETURN: if (h!=VIEW && h!=FILES) return FALSE; if (item>=0) Expand(); break;
    case VK_RIGHT: if (item+1<files.count) SelectImage(item+1); break;
    case VK_LEFT: if (item>0) SelectImage(item-1); break;
    case VK_ADD: case VK_OEM_PLUS: ChangeZoom(1); break;
    case VK_SUBTRACT: case VK_OEM_MINUS: ChangeZoom(-1); break;
    default: return FALSE;
    }
    return TRUE;
}

static BOOL taking;
static BOOL Take(int command) {
    if (taking) return FALSE;
    if (!EnsureFolders()) { Msg(NULL,TR(L"Dosya yazılamadı."),MB_ICONWARNING); return FALSE; }
    taking=TRUE;
    SYSTEMTIME t; GetLocalTime(&t);
    wchar_t name[100],path[MAX_PATH];
    swprintf(name,100,L"%ls %04u-%02u-%02u %02u.%02u.%02u.png",command==3?L"Page":L"Screenshot",
        t.wYear,t.wMonth,t.wDay,t.wHour,t.wMinute,t.wSecond);
    BOOL ok=PictureNextPath(shots,name,path);
    if (ok && command==3) {
        ok=PicturePage(path);
        if (!ok) { taking=FALSE; return FALSE; }
    } else if (ok) {
        int x=GetSystemMetrics(SM_XVIRTUALSCREEN),y=GetSystemMetrics(SM_YVIRTUALSCREEN);
        RECT area={x,y,x+GetSystemMetrics(SM_CXVIRTUALSCREEN),y+GetSystemMetrics(SM_CYVIRTUALSCREEN)};
        if (command==2 && !SelectRegion(&area)) { taking=FALSE; return FALSE; }
        BOOL visible=IsWindowVisible(g_hwnd) && !IsIconic(g_hwnd);
        if (visible) { ShowWindow(g_hwnd,SW_HIDE); DwmFlush(); Sleep(140); }
        ok=PictureDesktop(area,path);
        if (visible) { ShowWindow(g_hwnd,SW_SHOW); SetForegroundWindow(g_hwnd); }
    }
    taking=FALSE;
    if (ok) {
        wcscpy(current,shots); wcscpy(previous,path);
        if (shown) Refresh(path);
        else if (!RecBusy() && IsWindowVisible(g_hwnd)) ShowSectionExt(SEC_IMAGES);
        SetStatusText(path);
    } else Msg(NULL,TR(L"Dosya yazılamadı."),MB_ICONWARNING);
    return ok;
}
BOOL PhotoQuickShot(void) { return Take(1); }
void PictureMenu(HWND anchor) {
    RECT r; GetWindowRect(anchor,&r);
    HMENU m=CreatePopupMenu();
    AppendMenuW(m,MF_STRING,1,TR(L"Tüm ekran"));
    AppendMenuW(m,MF_STRING,2,TR(L"Bölge seç"));
    AppendMenuW(m,MF_STRING,3,TR(L"Tam sayfa görüntüsü"));
    int c=TrackPopupMenu(m,TPM_RETURNCMD|TPM_RIGHTBUTTON,r.left,r.bottom,0,g_hwnd,NULL);
    DestroyMenu(m); if(c) Take(c);
}
BOOL PhotosCommand(int id,int code) {
    if (id<P_ALBUMS || id>=P_END) return FALSE;
    switch(id) {
    case P_ALBUMS:
        if (code==LBN_SELCHANGE) {
            int i=(int)SendMessageW(ALBUMS,LB_GETCURSEL,0,0);
            if (i>=0 && i<albums.count && i!=album) {
                wcscpy(current,albums.v[i].path); Refresh(NULL);
            }
        }
        break;
    case P_FILES:
        if (code==LBN_SELCHANGE) {
            int idx=(int)SendMessageW(FILES,LB_GETCURSEL,0,0);
            if (idx!=item) SelectImage(idx);
        }
        if (code==LBN_DBLCLK && item>=0) Expand();
        break;
    case P_CAPTURE: PictureMenu(CTRL(id)); break;
    case P_IMPORT: Import(); break;
    case P_NEW: {
        wchar_t name[MAX_PATH];
        if (AskName(NULL,TR(L"Albüm adı"),L"",name) && !MakeAlbum(name))
            Msg(NULL,TR(L"Bu klasörde bu adda bir dosya zaten var."),MB_ICONWARNING);
        break;
    }
    case P_MORE: { RECT r; GetWindowRect(CTRL(id),&r); Menu(FALSE,(POINT){r.left,r.bottom}); break; }
    case P_SAVE: SaveSelected(); break;
    case P_ZOOM: ChangeZoom(0); break;
    case P_EXPAND: if (expanded || item>=0) Expand(); break;
    }
    return TRUE;
}

void PhotosCreate(HWND owner,BOOL trDirs) {
    ChildPath(root,g_root,trDirs?L"Görseller":L"Images");
    ChildPath(shots,root,trDirs?L"Ekran görüntüleri":L"Screenshots");
    ChildPath(imports,root,trDirs?L"İçe aktarılanlar":L"Imports");
    wcscpy(current,shots);
    for (int id=P_ALBUMS;id<=P_VIEW;id++) {
        DWORD style=WS_CHILD|WS_TABSTOP|(id==P_VIEW ? SS_OWNERDRAW|SS_NOTIFY :
            WS_VSCROLL|LBS_NOTIFY|LBS_NOINTEGRALHEIGHT|LBS_OWNERDRAWFIXED|LBS_HASSTRINGS);
        CTRL(id)=CreateWindowW(id==P_VIEW?L"STATIC":L"LISTBOX",L"",style,0,0,1,1,
            owner,(HMENU)(INT_PTR)id,GetModuleHandleW(NULL),NULL);
        SendMessageW(CTRL(id),WM_SETFONT,(WPARAM)g_fNorm,FALSE);
        if (id!=P_VIEW) SendMessageW(CTRL(id),LB_SETITEMHEIGHT,0,S(76));
        if (id!=P_VIEW) DarkScroll(CTRL(id));
        SetWindowSubclass(CTRL(id),PaneProc,id,0);
    }
    const wchar_t *labels[]={TR(L"Fotoğraf ekle"), TR(L"Ekran görüntüsü"), TR(L"Yeni albüm"),
        TR(L"Bu resmi farklı kaydet"), L"•••", TR(L"Sığdır"), TR(L"Genişlet")};
    wchar_t menu[120]; swprintf(menu,120,L"%ls  ▾",labels[1]); labels[1]=menu;
    for (int id=P_IMPORT;id<P_END;id++) {
        CTRL(id)=Btn(owner,labels[id-P_IMPORT],id,0,0,10,10);
        BtnStyle(CTRL(id),id==P_IMPORT?BST_GREEN:BST_GRAY,TRUE);
        if (id!=P_MORE) AddTip(CTRL(id),labels[id-P_IMPORT]);
        ShowWindow(CTRL(id),SW_HIDE);
    }
}
static int left[3],width[3];
void PhotosLayout(int w,int h) {
    const int order[]={P_IMPORT,P_NEW,P_CAPTURE,P_SAVE,P_ZOOM,P_EXPAND,P_MORE};
    int x=S(24),total=0,space=w-S(48)-S(6)*6;
    for (int i=0;i<7;i++) total+=BtnFitWidth(CTRL(order[i]));
    for (int i=0;i<7;i++) {
        HWND b=CTRL(order[i]); int bw=BtnFitWidth(b);
        if (total>space) bw=MulDiv(bw,space,total);
        if (i==3 && total<space) x+=space-total;
        MoveWindow(b,x,S(69),bw,S(40),TRUE); x+=bw+S(6);
    }
    int room=w-S(80); x=S(24);
    width[0]=room*24/100; width[1]=room*30/100; width[2]=room-width[0]-width[1];
    for (int i=0;i<3;i++) {
        if (expanded && i==2) { x=S(24); width[i]=w-S(48); }
        left[i]=x;
        MoveWindow(CTRL(P_ALBUMS+i),x,S(164),width[i],h-S(210),TRUE);
        x+=width[i]+S(16);
    }
}
void PhotosPaint(HDC dc,int w,int h) {
    (void)w; (void)h;
    const wchar_t *title[]={TR(L"Albümler"),TR(L"Görseller"),item<0?TR(L"Önizleme"):Leaf(files.v[item].path)};
    for(int i=expanded?2:0;i<3;i++) {
        RECT r={left[i],S(122),left[i]+width[i],S(164)};
        wchar_t label[320];
        if (i<2) swprintf(label,320,L"%ls  ·  %d",title[i],i?files.count:albums.count);
        Text(dc,r,i==2?title[i]:label,g_fSemi,C_WHITE,DT_LEFT);
    }
}
void PhotosDestroy(void) {
    shown=FALSE; generation++; item=album=-1;
    Clear(&albums); Clear(&files); ReleasePicture(&image);
}
void PhotosShow(BOOL visible) {
    if (shown==visible) return;
    shown=visible;
    DragAcceptFiles(g_hwnd,visible);
    for (int id=P_ALBUMS;id<P_END;id++)
        ShowWindow(CTRL(id),visible && (!expanded || id>=P_VIEW) && ActionVisible(id)?SW_SHOW:SW_HIDE);
    if (visible) {
        if (!EnsureFolders()) SetStatusText(TR(L"Dosya yazılamadı."));
        Refresh(previous);
        SetFocus(item>=0?FILES:ALBUMS);
    } else {
        previous[0]=0;
        if (item>=0) wcscpy(previous,files.v[item].path);
        PhotosDestroy();
    }
}
#ifdef VD_TEST
void PhotosTest(const wchar_t *action,const wchar_t *a) {
    BOOL ok=FALSE;
    wchar_t path[MAX_PATH];
    if (!wcscmp(action,L"SCREEN")) ok=Take(1);
    else if (!wcscmp(action,L"REGION")) ok=Take(2);
    else if (!wcscmp(action,L"PAGE")) ok=Take(3);
    else if (shown && !wcscmp(action,L"ALBUM")) ok=MakeAlbum(a);
    else if (shown && !wcscmp(action,L"ADD")) {
        ok=ImportOne(a,ImportTarget(),path);
        if (ok) AfterImport(path,0);
    } else if (shown && !wcscmp(action,L"SAVE") && item>=0) ok=PictureCopy(files.v[item].path,a,FALSE);
    TestLog(ok?"PHOTO ok":"PHOTO fail");
}
#endif
