#pragma once

#ifndef UNICODE
#define UNICODE
#endif
#include <windows.h>
#include <string>
#include "Icons.h"

enum TabId { T_HOME = 0, T_SETTINGS, T_ABOUT, T_LICENSE, T_SESSION, T_CHAT };

class TabBar {
public:
    TabId ActiveTab() const { return static_cast<TabId>(m_active); }

    void OpenSessionTab(HWND h, const std::wstring& title);
    void SetSessionTitle(HWND h, const std::wstring& title);
    void CloseSessionTab(HWND h);
    void OpenChatTab(HWND h, const std::wstring& title);
    void CloseChatTab(HWND h);

    RECT BtnRect(HWND h, WinBtn b) const;
    WinBtn HitButton(HWND h, int x, int y) const;
    int HitTab(HWND h, int x, int y) const;
    int HitIcon(HWND h, int x, int y) const;
    int HitScrollBtn(HWND h, int x, int y) const;
    bool IsClickableAt(HWND h, int x, int y) const;

    void Paint(HWND h, HDC mem, int width) const;
    bool OnMouseMove(HWND h, int x, int y);
    void OnMouseLeave();
    bool OnLButtonDown(HWND h, int x, int y, bool& tabChanged, bool& sessionClosed);
    bool OnLButtonUp(HWND h, int x, int y);

private:
    int TabIndexOf(int id) const;
    int TotalTabsWidth() const;
    bool NeedsScroll(HWND h, int& outViewRight, int& outMaxScroll) const;
    RECT ScrollBtnRect(HWND h, int which) const; // 0 = left, 1 = right
    RECT TabRect(int idx) const;
    RECT TabCloseRect(int idx) const;
    RECT IconRect(HWND h, int which) const;
    void SetActiveTab(HWND h, int id);
    void OpenOrFocusTab(HWND h, int id);
    void CloseTab(HWND h, int idx);
    void EnsureTabVisible(HWND h, int idx);

    int m_tabs[6] = { T_HOME, 0, 0, 0, 0, 0 };
    int m_tabCount = 1;
    int m_active = T_HOME;
    std::wstring m_sessionTitle;
    std::wstring m_chatTitle;
    int m_hoverTab = -1;
    bool m_hoverTabClose = false;
    int m_hoverIcon = -1;
    int m_hoverScroll = -1;
    mutable int m_scrollX = 0;
    WinBtn m_hoverBtn = WinBtn::None;
    WinBtn m_downBtn = WinBtn::None;
};
