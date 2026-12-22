// Windows DPAPI protects the queue for the current user. Only the UI thread
// changes membership. Never serialize handles, cookies or captured streams.
#include "common.h"
#include <wincrypt.h>
typedef struct {
    DWORD audio, playlist, quality, subs, sb, page;
    wchar_t url[2048], dest[MAX_PATH];
} Ticket;
typedef struct { DWORD magic,count; Ticket ticket[64]; } Snapshot;
#define QUEUE_MAGIC 0x31514456u
static BOOL blocked;
static BOOL Paths(wchar_t *dir,wchar_t *path) {
    lstrcpynW(dir,g_ini,MAX_PATH);
    wchar_t *p=wcsrchr(dir,L'\\');
    if (!p || p-dir>MAX_PATH-32) return FALSE;
    *p=0; PathJoin(path,dir,L"queue.dat"); return TRUE;
}
static DWORD Length(DWORD n) { return offsetof(Snapshot,ticket)+n*sizeof(Ticket); }
static BOOL Store(const wchar_t *dir,const wchar_t *path,Snapshot *s) {
    DATA_BLOB in={Length(s->count),(BYTE *)s}, enc={0};
    if (!CryptProtectData(&in,L"VideoDownloader queue",NULL,NULL,NULL,CRYPTPROTECT_UI_FORBIDDEN,&enc)) return FALSE;
    BOOL ok=FALSE;
    wchar_t tmp[MAX_PATH];
    if (GetTempFileNameW(dir,L"vdq",0,tmp)) {
        HANDLE h=CreateFileW(tmp,GENERIC_WRITE,0,NULL,TRUNCATE_EXISTING,FILE_ATTRIBUTE_NORMAL,NULL);
        if (h!=INVALID_HANDLE_VALUE) ok=CommitFile(h,tmp,path,WriteBytes(h,enc.pbData,enc.cbData));
        else DeleteFileW(tmp);
    }
    LocalFree(enc.pbData);
    return ok;
}
BOOL QueueSave(void) {
    wchar_t dir[MAX_PATH],path[MAX_PATH];
    if (blocked || !Paths(dir,path)) return FALSE;
    if (!g_njobs) return DeleteFileW(path) || GetLastError()==ERROR_FILE_NOT_FOUND;
    Snapshot *s=calloc(1,sizeof(*s)); if (!s) return FALSE;
    s->magic=QUEUE_MAGIC;
    for (int i=0;i<g_njobs;i++) {
        Job *j=g_jobs[i];
        if (j->state==4 || j->state==5 || j->stop==2) continue;
        Ticket *t=&s->ticket[s->count++];
        t->audio=j->audio; t->playlist=j->playlist; t->quality=j->quality;
        // A restored capture has a page but no live stream until the user
        // opens it again. Keep this distinction across subsequent restarts.
        t->subs=j->subs; t->sb=j->sb; t->page=j->caught || j->page[0]!=0;
        lstrcpynW(t->url,t->page?j->page:j->url,ARRAYSIZE(t->url));
        lstrcpynW(t->dest,j->dest,MAX_PATH);
    }
    BOOL ok=s->count ? Store(dir,path,s) : (DeleteFileW(path) || GetLastError()==ERROR_FILE_NOT_FOUND);
    SecureZeroMemory(s,sizeof(*s)); free(s);
    return ok;
}
static BOOL TicketOk(const Ticket *t) {
    return !t->url[2047] && !t->dest[MAX_PATH-1] && UrlOk(t->url) &&
        t->audio<=1 && t->playlist<=1 && t->quality<=8 && t->subs<=3 && t->sb<=1 && t->page<=1;
}
static BOOL Restore(DATA_BLOB plain,int *next) {
    const Snapshot *s=(const Snapshot *)plain.pbData;
    if (plain.cbData<Length(0) || s->magic!=QUEUE_MAGIC || s->count>64 ||
        plain.cbData!=Length(s->count)) return FALSE;
    // Bozuk bir satır yüzünden bütün sıra kaybolmasın: yalnız o satır atlanır.
    DWORD good=0;
    for (DWORD i=0;i<s->count;i++) good+=TicketOk(&s->ticket[i]);
    if (s->count && !good) return FALSE;
    for (DWORD i=0;i<s->count;i++) {
        const Ticket *t=&s->ticket[i];
        if (!TicketOk(t)) continue;
        Job *j=calloc(1,sizeof(*j));
        if (!j) { while (g_njobs) free(g_jobs[--g_njobs]); blocked=TRUE; return FALSE; }
        j->id=(*next)++; j->state=t->page ? 3 : 2; j->errKind=t->page ? 3 : 0;
        j->audio=t->audio; j->playlist=t->playlist; j->quality=t->quality;
        j->subs=t->subs; j->sb=t->sb;
        wcscpy(j->url,t->url); wcscpy(j->dest,t->dest);
        if (t->page) {
            wcscpy(j->page,t->url);
            lstrcpynW(j->err,TR(L"Bu sayfada video otomatik bulunamadı. Satırdaki \"TEKRAR DENE\" ile videoyu program içi tarayıcıda oynatıp yakalayabilirsin."),ARRAYSIZE(j->err));
        }
        g_jobs[g_njobs++]=j;
    }
    return TRUE;
}
BOOL QueueLoad(int *next) {
    wchar_t dir[MAX_PATH],path[MAX_PATH];
    if (g_njobs || !Paths(dir,path)) return FALSE;
    HANDLE h=CreateFileW(path,GENERIC_READ,FILE_SHARE_READ,NULL,OPEN_EXISTING,0,NULL);
    if (h==INVALID_HANDLE_VALUE) { blocked=GetLastError()!=ERROR_FILE_NOT_FOUND; return !blocked; }
    SetLastError(NO_ERROR);
    DWORD n=GetFileSize(h,NULL),read=0;
    BOOL unreadable=n==INVALID_FILE_SIZE && GetLastError()!=NO_ERROR;
    DATA_BLOB in={n,n && n<=sizeof(Snapshot)+4096?malloc(n):NULL}, plain={0};
    if (n && n<=sizeof(Snapshot)+4096 &&
        (!in.pbData || !ReadFile(h,in.pbData,n,&read,NULL) || read!=n)) unreadable=TRUE;
    CloseHandle(h);
    if (unreadable) { free(in.pbData); blocked=TRUE; return FALSE; }
    BOOL ok=in.pbData && CryptUnprotectData(&in,NULL,NULL,NULL,NULL,CRYPTPROTECT_UI_FORBIDDEN,&plain);
    blocked=FALSE;
    free(in.pbData);
    if (ok) {
        ok=Restore(plain,next);
        SecureZeroMemory(plain.pbData,plain.cbData); LocalFree(plain.pbData);
    }
    if (!ok && !blocked) {
        // Do not overwrite a previous backup, or let its presence permanently
        // disable queue persistence when another snapshot becomes invalid.
        wchar_t backup[MAX_PATH],name[32];
        blocked=TRUE;
        for (int i=0;i<1000;i++) {
            if (i) swprintf(name,ARRAYSIZE(name),L"queue.dat.%d.bak",i);
            else wcscpy(name,L"queue.dat.bak");
            PathJoin(backup,dir,name);
            if (MoveFileW(path,backup)) { blocked=FALSE; break; }
            DWORD err=GetLastError();
            if (err!=ERROR_ALREADY_EXISTS && err!=ERROR_FILE_EXISTS) break;
        }
    }
    return ok;
}
