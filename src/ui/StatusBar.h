#pragma once

#ifndef UNICODE
#define UNICODE
#endif
#include <windows.h>
#include <string>
#include "../net/ServerClient.h"

class StatusBar {
public:
    void Tick();
    void Paint(HDC mem, int width, int height, ServerState state, const std::wstring& sessionText) const;

private:
    static COLORREF LerpColor(COLORREF a, COLORREF b, double t);
    int m_phase = 0;
};
