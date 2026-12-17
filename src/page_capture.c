// A single WebView2 compositor snapshot avoids seams and repeated sticky headers.
#define COBJMACROS
#include "images.h"
#include "wv/WebView2.h"
#include <wincrypt.h>

typedef struct {
    ICoreWebView2CallDevToolsProtocolMethodCompletedHandler iface;
    LONG refs;
    UINT_PTR token;
    BOOL metrics;
} Request;

static UINT_PTR serial;
static ICoreWebView2 *browser;
static HWND pageWindow;
static wchar_t destination[MAX_PATH];
static BOOL Call(BOOL metrics, const wchar_t *params);

static double Attribute(const wchar_t *p, const wchar_t *name) {
    if (!p) return 0;
    const wchar_t *end = wcschr(p,L'}'), *key = wcsstr(p,name);
    if (!end || !key || key >= end) return 0;
    const wchar_t *colon = wcschr(key,L':');
    if (!colon || colon >= end) return 0;
    double val = wcstod(colon + 1, NULL);
    return isfinite(val) && val > 0 && val <= 10000000 ? val : 0;
}

static BOOL PageClip(const wchar_t *json, wchar_t *out, size_t cap) {
    const wchar_t *css = wcsstr(json,L"\"cssContentSize\"");
    const wchar_t *px = wcsstr(json,L"\"contentSize\"");
    if (!css) css = px;
    double w = ceil(Attribute(css,L"\"width\"")), h = ceil(Attribute(css,L"\"height\""));
    if (!w || !h) return FALSE;
    double pw = fmax(w, Attribute(px,L"\"width\"")), ph = fmax(h, Attribute(px,L"\"height\""));
    double scale = fmin(1, fmin(32000 / fmax(pw,ph), sqrt(48000000.0 / (pw*ph))));
    if (scale < 0.01) return FALSE;
    int n = swprintf(out, cap, L"{\"format\":\"png\",\"fromSurface\":true,\"captureBeyondViewport\":true,"
        L"\"clip\":{\"x\":0,\"y\":0,\"width\":%.0f,\"height\":%.0f,\"scale\":%.8f}}",w,h,scale);
    return n > 0 && (size_t)n < cap;
}

static BOOL SaveSnapshot(const wchar_t *json) {
    const wchar_t *data = wcsstr(json,L"\"data\"");
    if (!data || !(data=wcschr(data+6,L':')) || !(data=wcschr(data+1,L'"'))) return FALSE;
    data++;
    const wchar_t *end = wcschr(data,L'"');
    if (!end || end-data < 32 || end-data > (128 << 20)) return FALSE;
    DWORD len = (DWORD)(end-data), size = 0;
    if (!CryptStringToBinaryW(data,len,CRYPT_STRING_BASE64,NULL,&size,NULL,NULL) || size < 24) return FALSE;
    BYTE *png = malloc(size);
    if (!png) return FALSE;
    BOOL ok = CryptStringToBinaryW(data,len,CRYPT_STRING_BASE64,png,&size,NULL,NULL) &&
              !memcmp(png,"\x89PNG\r\n\x1a\n",8);
    wchar_t tmp[MAX_PATH], dir[MAX_PATH];
    lstrcpynW(dir,destination,MAX_PATH);
    wchar_t *slash = wcsrchr(dir,L'\\');
    if (slash) *slash = 0;
    ok = ok && slash && GetTempFileNameW(dir,L"vdp",0,tmp);
    if (ok) {
        HANDLE f = CreateFileW(tmp,GENERIC_WRITE,0,NULL,TRUNCATE_EXISTING,0,NULL);
        ok = f != INVALID_HANDLE_VALUE;
        if (ok) {
            ok = WriteBytes(f,png,size) && FlushFileBuffers(f);
            if (!CloseHandle(f)) ok = FALSE;
        }
        Picture check = {0};
        ok = ok && PictureLoad(tmp,32,32,&check) && MoveFileExW(tmp,destination,MOVEFILE_WRITE_THROUGH);
        if (check.bitmap) DeleteObject(check.bitmap);
        if (!ok) DeleteFileW(tmp);
    }
    free(png);
    return ok;
}

typedef ICoreWebView2CallDevToolsProtocolMethodCompletedHandler Handler;
static ULONG STDMETHODCALLTYPE Add(Handler *p) { return InterlockedIncrement(&((Request *)p)->refs); }
static ULONG STDMETHODCALLTYPE Release(Handler *p) {
    LONG count = InterlockedDecrement(&((Request *)p)->refs);
    if (!count) free(p);
    return count;
}
static HRESULT STDMETHODCALLTYPE Query(Handler *p, REFIID id, void **out) {
    if (!out) return E_POINTER;
    *out = NULL;
    if (!IsEqualIID(id,&IID_IUnknown) && !IsEqualIID(id,&IID_ICoreWebView2CallDevToolsProtocolMethodCompletedHandler)) return E_NOINTERFACE;
    *out = p; Add(p); return S_OK;
}
static HRESULT STDMETHODCALLTYPE Complete(Handler *p, HRESULT hr, LPCWSTR json) {
    Request *r = (Request *)p;
    if (serial != r->token || !browser) return S_OK;
    BOOL ok = SUCCEEDED(hr) && json;
    if (r->metrics) {
        wchar_t params[320];
        if (ok && PageClip(json,params,ARRAYSIZE(params)) && Call(FALSE,params)) return S_OK;
        ok = FALSE;
    } else ok = ok && SaveSnapshot(json);
    PostMessageW(pageWindow, WM_PAGE_READY, serial, ok);
    return S_OK;
}
static ICoreWebView2CallDevToolsProtocolMethodCompletedHandlerVtbl vt = { Query, Add, Release, Complete };
static BOOL Call(BOOL metrics, const wchar_t *params) {
    Request *r = calloc(1,sizeof(*r));
    if (!r) return FALSE;
    r->iface.lpVtbl = &vt; r->refs = 1; r->token = serial; r->metrics = metrics;
    HRESULT hr = ICoreWebView2_CallDevToolsProtocolMethod(browser,
        metrics ? L"Page.getLayoutMetrics" : L"Page.captureScreenshot",params,&r->iface);
    Release(&r->iface);
    return SUCCEEDED(hr);
}

void PageCancel(void) {
    ++serial;
    browser = NULL; pageWindow = NULL;
}
UINT_PTR PageStart(void *view, HWND window, const wchar_t *path) {
    PageCancel();
    browser = view; pageWindow = window;
    lstrcpynW(destination,path,MAX_PATH);
    if (!Call(TRUE,L"{}")) { PageCancel(); return 0; }
    return serial;
}
