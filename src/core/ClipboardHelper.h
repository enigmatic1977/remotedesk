#pragma once

#ifndef UNICODE
#define UNICODE
#endif
#include <windows.h>
#include <string>
#include <vector>

class ClipboardHelper {
public:
    static bool CopyText(HWND owner, const wchar_t* text);
    static bool GetDropFiles(HWND owner, std::vector<std::wstring>& outPaths);
    static bool SetDropFiles(HWND owner, const std::vector<std::wstring>& paths);
};
