// Common validation for resumable tool downloads. A byte range is useful only
// when its first byte matches the local file and the full length is known.
#pragma once
#include <wininet.h>

static BOOL ParseRange(const wchar_t *range, long long offset, long long length,
                       long long *total, long long *end) {
    long long first, last, size;
    wchar_t extra;
    if (swscanf(range, L"bytes %lld-%lld/%lld%c", &first, &last, &size, &extra) != 3 ||
        offset < 0 || first != offset || last < first || size <= last ||
        (length > 0 && last - first + 1 != length) || (*total && *total != size)) return FALSE;
    *total = size;
    *end = last + 1;
    return TRUE;
}
static BOOL ResetPart(HANDLE file, long long *offset, long long *total) {
    LARGE_INTEGER zero = {0};
    if (!SetFilePointerEx(file, zero, NULL, FILE_BEGIN) || !SetEndOfFile(file)) return FALSE;
    *offset = *total = 0;
    return TRUE;
}
enum { PART_READ, PART_RETRY, PART_FAIL };
static int PreparePart(HINTERNET stream, HANDLE file, long long *offset, long long *total, long long *end) {
    DWORD status = 0, len = sizeof(status);
    if (!HttpQueryInfoW(stream, HTTP_QUERY_STATUS_CODE | HTTP_QUERY_FLAG_NUMBER, &status, &len, NULL)) return PART_RETRY;
    if (status == 416 && *offset)
        return ResetPart(file, offset, total) ? PART_RETRY : PART_FAIL;
    if (status != 200 && status != 206) return PART_RETRY;
    wchar_t field[128] = {0};
    len = sizeof(field) - sizeof(wchar_t);
    long long length = 0;
    if (HttpQueryInfoW(stream, HTTP_QUERY_CONTENT_LENGTH, field, &len, NULL)) {
        length = _wtoi64(field);
        if (length <= 0) return PART_FAIL;
    }
    if (status == 200) {
        if (*offset && !ResetPart(file, offset, total)) return PART_FAIL;
        *end = *total = length;
        return PART_READ;
    }
    len = sizeof(field) - sizeof(wchar_t);
    if (!HttpQueryInfoW(stream, HTTP_QUERY_CONTENT_RANGE, field, &len, NULL) ||
        !ParseRange(field, *offset, length, total, end)) {
        return *offset && ResetPart(file, offset, total) ? PART_RETRY : PART_FAIL;
    }
    return PART_READ;
}
