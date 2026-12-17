#pragma once
#include "common.h"

#define PIC_MAX_PIXELS 64000000ULL
#define PIC_MAX_EDGE 32760
#define WM_PIC_READY (WM_APP + 61)
#define WM_PAGE_READY (WM_APP + 62)
#define SEC_IMAGES 4

typedef struct {
    HBITMAP bitmap;
    int width, height, originalW, originalH;
} Picture;
BOOL PictureLoad(const wchar_t *path, int maxW, int maxH, Picture *out);
BOOL PictureSupported(const wchar_t *name);
BOOL PictureCopy(const wchar_t *source, const wchar_t *dest, BOOL replace);
BOOL PictureSaveAs(HWND owner, const wchar_t *path);
BOOL PictureNextPath(const wchar_t *folder, const wchar_t *name, wchar_t *out);
BOOL PictureDesktop(RECT area, const wchar_t *path);
BOOL PicturePage(const wchar_t *path);
BOOL SelectRegion(RECT *out);
void PictureMenu(HWND anchor);
BOOL PhotoQuickShot(void);
BOOL PhotosMeasure(MEASUREITEMSTRUCT *data);
void PhotosCreate(HWND owner, BOOL trDirs);
void PhotosLayout(int w, int h);
void PhotosShow(BOOL visible);
void PhotosPaint(HDC dc, int w, int h);
BOOL PhotosCommand(int id, int code);
BOOL PhotosDraw(DRAWITEMSTRUCT *d);
BOOL PhotosKey(MSG *msg);
void PhotosDrop(HDROP drop);
void PhotosDestroy(void);
void PhotosThumbnail(LPARAM result);
#ifdef VD_TEST
void PhotosTest(const wchar_t *action, const wchar_t *a);
#endif
UINT_PTR PageStart(void *view, HWND window, const wchar_t *path);
void PageCancel(void);
