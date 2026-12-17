// Windows Imaging Component. Decoders never keep the source locked between draws.
#define COBJMACROS
#include "images.h"
#include <wincodec.h>
#include <commdlg.h>

#define DROP(p) do { if (p) (p)->lpVtbl->Release(p); } while (0)
static IWICImagingFactory *Factory(void) {
    IWICImagingFactory *f = NULL;
    CoCreateInstance(&CLSID_WICImagingFactory, NULL, CLSCTX_INPROC_SERVER,
                     &IID_IWICImagingFactory, (void **)&f);
    return f;
}

BOOL PictureSupported(const wchar_t *name) {
    static const wchar_t *const extensions[] = { L".jpg", L".jpeg", L".png", L".gif", L".bmp", L".tif", L".tiff", L".webp" };
    const wchar_t *ext = wcsrchr(name, L'.');
    if (!ext) return FALSE;
    for (size_t i = 0; i < ARRAYSIZE(extensions); ++i) if (!_wcsicmp(ext, extensions[i])) return TRUE;
    return FALSE;
}

static BOOL Dimensions(UINT w, UINT h) {
    return w && h && w <= PIC_MAX_EDGE && h <= PIC_MAX_EDGE && (ULONGLONG)w*h <= PIC_MAX_PIXELS;
}

static WICBitmapTransformOptions Orientation(IWICBitmapFrameDecode *frame) {
    IWICMetadataQueryReader *reader = NULL;
    if (FAILED(IWICBitmapFrameDecode_GetMetadataQueryReader(frame, &reader))) return WICBitmapTransformRotate0;
    PROPVARIANT v = {0};
    if (FAILED(IWICMetadataQueryReader_GetMetadataByName(reader, L"/app1/ifd/{ushort=274}", &v)))
        IWICMetadataQueryReader_GetMetadataByName(reader, L"/ifd/{ushort=274}", &v);
    UINT index = v.vt == VT_UI2 ? v.uiVal : 0;
    PropVariantClear(&v);
    DROP(reader);
    static const WICBitmapTransformOptions ops[] = {
        0, 0, WICBitmapTransformFlipHorizontal, WICBitmapTransformRotate180, WICBitmapTransformFlipVertical,
        WICBitmapTransformRotate90 | WICBitmapTransformFlipHorizontal, WICBitmapTransformRotate90,
        WICBitmapTransformRotate270 | WICBitmapTransformFlipHorizontal, WICBitmapTransformRotate270
    };
    return index < ARRAYSIZE(ops) ? ops[index] : 0;
}

BOOL PictureLoad(const wchar_t *path, int maxW, int maxH, Picture *out) {
    *out = (Picture){0};
    IWICImagingFactory *factory = Factory();
    IWICBitmapDecoder *dec = NULL;
    IWICBitmapFrameDecode *frame = NULL;
    IWICBitmapScaler *scale = NULL;
    IWICBitmapFlipRotator *rotator = NULL;
    IWICFormatConverter *conv = NULL;
    UINT w, h;
    if (!factory || FAILED(IWICImagingFactory_CreateDecoderFromFilename(factory, path, NULL, GENERIC_READ,
            WICDecodeMetadataCacheOnDemand, &dec)) || FAILED(IWICBitmapDecoder_GetFrame(dec, 0, &frame)) ||
        FAILED(IWICBitmapFrameDecode_GetSize(frame, &w, &h)) || !Dimensions(w,h)) goto done;

    WICBitmapTransformOptions rot = Orientation(frame);
    BOOL turn = rot & 1;
    out->originalW = turn ? h : w;
    out->originalH = turn ? w : h;
    IWICBitmapSource *source = (IWICBitmapSource *)frame;
    double k = fmin((double)maxW / out->originalW, (double)maxH / out->originalH);
    if (k < 1) {
        w = (UINT)fmax(1, w*k + 0.5);
        h = (UINT)fmax(1, h*k + 0.5);
        if (FAILED(IWICImagingFactory_CreateBitmapScaler(factory, &scale)) ||
            FAILED(IWICBitmapScaler_Initialize(scale, source, w, h, WICBitmapInterpolationModeFant))) goto done;
        source = (IWICBitmapSource *)scale;
    }
    if (rot) {
        if (FAILED(IWICImagingFactory_CreateBitmapFlipRotator(factory, &rotator)) ||
            FAILED(IWICBitmapFlipRotator_Initialize(rotator, source, rot))) goto done;
        source = (IWICBitmapSource *)rotator;
    }
    if (FAILED(IWICBitmapSource_GetSize(source, &w, &h)) || !Dimensions(w,h) ||
        FAILED(IWICImagingFactory_CreateFormatConverter(factory, &conv)) ||
        FAILED(IWICFormatConverter_Initialize(conv, source, &GUID_WICPixelFormat32bppPBGRA,
                WICBitmapDitherTypeNone, NULL, 0, WICBitmapPaletteTypeCustom))) goto done;
    BITMAPINFO bi = {0};
    bi.bmiHeader = (BITMAPINFOHEADER){sizeof(BITMAPINFOHEADER), (LONG)w, -(LONG)h, 1, 32, BI_RGB};
    void *bits = NULL;
    HBITMAP bmp = CreateDIBSection(NULL, &bi, DIB_RGB_COLORS, &bits, NULL, 0);
    if (!bmp) goto done;
    if (FAILED(IWICFormatConverter_CopyPixels(conv, NULL, w*4, w*h*4, bits))) DeleteObject(bmp);
    else { out->bitmap = bmp; out->width = w; out->height = h; }
done:
    DROP(conv); DROP(rotator); DROP(scale); DROP(frame); DROP(dec); DROP(factory);
    return out->bitmap != NULL;
}

static BOOL TemporarySibling(const wchar_t *path, wchar_t *tmp) {
    wchar_t dir[MAX_PATH], *name = NULL;
    DWORD n = GetFullPathNameW(path, MAX_PATH, dir, &name);
    if (!n || n >= MAX_PATH || !name) return FALSE;
    *name = 0;
    return GetTempFileNameW(dir, L"vdi", 0, tmp) != 0;
}

BOOL PictureDesktop(RECT area, const wchar_t *path) {
    int w = area.right - area.left, h = area.bottom - area.top;
    wchar_t tmp[MAX_PATH];
    if (!Dimensions(w,h) || !TemporarySibling(path,tmp)) return FALSE;
    HDC screen = GetDC(NULL), dc = screen ? CreateCompatibleDC(screen) : NULL;
    HBITMAP bmp = dc ? CreateCompatibleBitmap(screen, w, h) : NULL;
    HGDIOBJ old = bmp ? SelectObject(dc, bmp) : NULL;
    BOOL ok = old && BitBlt(dc, 0, 0, w, h, screen, area.left, area.top, SRCCOPY | CAPTUREBLT);
    if (old) SelectObject(dc, old);
    if (dc) DeleteDC(dc);
    if (screen) ReleaseDC(NULL, screen);
    IWICImagingFactory *f = Factory();
    IWICBitmap *image = NULL;
    IWICStream *s = NULL;
    IWICBitmapEncoder *encoder = NULL;
    IWICBitmapFrameEncode *frame = NULL;
    WICPixelFormatGUID fmt = GUID_WICPixelFormat24bppBGR;
    ok = ok && f && SUCCEEDED(IWICImagingFactory_CreateBitmapFromHBITMAP(f, bmp, NULL, WICBitmapIgnoreAlpha, &image)) &&
        SUCCEEDED(IWICImagingFactory_CreateStream(f, &s)) &&
        SUCCEEDED(IWICStream_InitializeFromFilename(s, tmp, GENERIC_WRITE)) &&
        SUCCEEDED(IWICImagingFactory_CreateEncoder(f, &GUID_ContainerFormatPng, NULL, &encoder)) &&
        SUCCEEDED(IWICBitmapEncoder_Initialize(encoder, (IStream *)s, WICBitmapEncoderNoCache)) &&
        SUCCEEDED(IWICBitmapEncoder_CreateNewFrame(encoder, &frame, NULL)) &&
        SUCCEEDED(IWICBitmapFrameEncode_Initialize(frame, NULL)) &&
        SUCCEEDED(IWICBitmapFrameEncode_SetSize(frame, w, h)) &&
        SUCCEEDED(IWICBitmapFrameEncode_SetPixelFormat(frame, &fmt)) &&
        SUCCEEDED(IWICBitmapFrameEncode_WriteSource(frame, (IWICBitmapSource *)image, NULL)) &&
        SUCCEEDED(IWICBitmapFrameEncode_Commit(frame)) && SUCCEEDED(IWICBitmapEncoder_Commit(encoder));
    DROP(frame); DROP(encoder); DROP(s); DROP(image); DROP(f);
    if (bmp) DeleteObject(bmp);
    if (ok && MoveFileExW(tmp, path, MOVEFILE_WRITE_THROUGH)) return TRUE;
    DeleteFileW(tmp);
    return FALSE;
}

// Never reuse a name solely because the folder enumeration missed a file.
BOOL PictureNextPath(const wchar_t *folder, const wchar_t *name, wchar_t *out) {
    const wchar_t *dot = wcsrchr(name, L'.');
    if (!dot || dot == name || wcspbrk(name, L"/\\:") || !PictureSupported(name)) return FALSE;
    for (int n = 1; n <= 9999; n++) {
        int len = n == 1 ? swprintf(out, MAX_PATH, L"%ls\\%ls", folder, name)
            : swprintf(out, MAX_PATH, L"%ls\\%.*ls (%d)%ls", folder, (int)(dot-name), name, n, dot);
        if (len <= 0 || len >= MAX_PATH) return FALSE;
        if (GetFileAttributesW(out) == INVALID_FILE_ATTRIBUTES) return GetLastError() == ERROR_FILE_NOT_FOUND;
    }
    return FALSE;
}

BOOL PictureCopy(const wchar_t *source, const wchar_t *dest, BOOL replace) {
    wchar_t tmp[MAX_PATH];
    const wchar_t *ext = wcsrchr(source, L'.'), *to = wcsrchr(dest, L'.');
    if (!ext || !to || !PictureSupported(source) || !_wcsicmp(source,dest)) return FALSE;
    BOOL jpeg=(!_wcsicmp(ext,L".jpg") || !_wcsicmp(ext,L".jpeg")) &&
              (!_wcsicmp(to,L".jpg") || !_wcsicmp(to,L".jpeg"));
    BOOL tiff=(!_wcsicmp(ext,L".tif") || !_wcsicmp(ext,L".tiff")) &&
              (!_wcsicmp(to,L".tif") || !_wcsicmp(to,L".tiff"));
    if ((_wcsicmp(ext,to) && !jpeg && !tiff) || !TemporarySibling(dest,tmp)) return FALSE;
    if (CopyFileW(source,tmp,FALSE)) {
        SetFileAttributesW(tmp, FILE_ATTRIBUTE_NORMAL);
        if (MoveFileExW(tmp,dest,MOVEFILE_WRITE_THROUGH | (replace ? MOVEFILE_REPLACE_EXISTING : 0))) return TRUE;
    }
    DeleteFileW(tmp);
    return FALSE;
}

BOOL PictureSaveAs(HWND owner, const wchar_t *path) {
    const wchar_t *file = wcsrchr(path,L'\\'), *ext = wcsrchr(path,L'.');
    if (!file || !ext || !PictureSupported(path)) return FALSE;
    wchar_t dest[MAX_PATH], filter[80] = {0};
    lstrcpynW(dest,file+1,MAX_PATH);
    int n = swprintf(filter,40,L"%ls (*%ls)",ext+1,ext);
    swprintf(filter+n+1,38,L"*%ls",ext);
    OPENFILENAMEW of = {sizeof(of)};
    of.hwndOwner = owner; of.lpstrFile = dest; of.nMaxFile = MAX_PATH;
    of.lpstrFilter = filter; of.lpstrDefExt = ext + 1;
    of.lpstrTitle = TR(L"Bu resmi farklı kaydet");
    of.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
    if (!GetSaveFileNameW(&of)) return FALSE;
    if (!PictureCopy(path,dest,TRUE)) { Msg(owner,TR(L"Dosya yazılamadı."),MB_ICONWARNING); return FALSE; }
    SetStatusText(dest);
    return TRUE;
}
