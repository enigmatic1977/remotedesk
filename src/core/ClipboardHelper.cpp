#include "ClipboardHelper.h"
#include <shellapi.h>
#include <shlobj.h>
#include <cstring>
#include <cwchar>

bool ClipboardHelper::CopyText(HWND owner, const wchar_t* text) {
    if (!text || !OpenClipboard(owner)) return false;
    EmptyClipboard();
    size_t len = wcslen(text);
    HGLOBAL mem = GlobalAlloc(GMEM_MOVEABLE, (len + 1) * sizeof(wchar_t));
    if (mem) {
        wchar_t* dst = (wchar_t*)GlobalLock(mem);
        if (dst) {
            memcpy(dst, text, (len + 1) * sizeof(wchar_t));
            GlobalUnlock(mem);
            SetClipboardData(CF_UNICODETEXT, mem);
        }
    }
    CloseClipboard();
    return true;
}

bool ClipboardHelper::GetDropFiles(HWND owner, std::vector<std::wstring>& outPaths) {
    outPaths.clear();
    if (!IsClipboardFormatAvailable(CF_HDROP)) return false;
    if (!OpenClipboard(owner)) return false;

    HANDLE hDrop = GetClipboardData(CF_HDROP);
    if (hDrop) {
        UINT count = DragQueryFileW(static_cast<HDROP>(hDrop), 0xFFFFFFFF, nullptr, 0);
        for (UINT i = 0; i < count; ++i) {
            UINT len = DragQueryFileW(static_cast<HDROP>(hDrop), i, nullptr, 0);
            if (len > 0) {
                std::wstring path(len + 1, L'\0');
                if (DragQueryFileW(static_cast<HDROP>(hDrop), i, &path[0], len + 1) > 0) {
                    path.resize(wcslen(path.c_str()));
                    outPaths.push_back(std::move(path));
                }
            }
        }
    }
    CloseClipboard();
    return !outPaths.empty();
}

bool ClipboardHelper::SetDropFiles(HWND owner, const std::vector<std::wstring>& paths) {
    if (paths.empty()) return false;
    size_t chars = 1; // final double-null terminator
    for (const auto& p : paths) {
        chars += p.size() + 1;
    }

    size_t totalBytes = sizeof(DROPFILES) + chars * sizeof(wchar_t);
    HGLOBAL mem = GlobalAlloc(GMEM_MOVEABLE | GMEM_ZEROINIT, totalBytes);
    if (!mem) return false;

    BYTE* base = static_cast<BYTE*>(GlobalLock(mem));
    if (!base) {
        GlobalFree(mem);
        return false;
    }

    auto* df = reinterpret_cast<DROPFILES*>(base);
    df->pFiles = sizeof(DROPFILES);
    df->fWide = TRUE;

    wchar_t* dst = reinterpret_cast<wchar_t*>(base + sizeof(DROPFILES));
    for (const auto& p : paths) {
        memcpy(dst, p.c_str(), (p.size() + 1) * sizeof(wchar_t));
        dst += p.size() + 1;
    }
    *dst = L'\0';
    GlobalUnlock(mem);

    if (!OpenClipboard(owner)) {
        GlobalFree(mem);
        return false;
    }
    EmptyClipboard();
    if (!SetClipboardData(CF_HDROP, mem)) {
        GlobalFree(mem);
        CloseClipboard();
        return false;
    }
    CloseClipboard();
    return true;
}
