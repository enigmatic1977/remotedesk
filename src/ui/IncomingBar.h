#pragma once

#ifndef UNICODE
#define UNICODE
#endif
#include <windows.h>
#include <string>

enum class IncomingBarMode {
    Hidden = 0,
    ApprovalPrompt,
    ActiveHost
};

class IncomingBar {
public:
    static constexpr int BAR_HEIGHT = 46;

    void Show(const std::string& fromRawId, const std::wstring& fromFormattedId);
    void ShowActiveHost(const std::string& fromRawId, const std::wstring& fromFormattedId);
    void Hide();
    bool IsVisible() const { return m_mode != IncomingBarMode::Hidden; }
    IncomingBarMode Mode() const { return m_mode; }
    const std::string& FromRawId() const { return m_fromRawId; }

    void Paint(HDC mem, int width, int height) const;
    bool IsClickableAt(int width, int height, int x, int y) const;
    bool OnMouseMove(int width, int height, int x, int y);
    void OnMouseLeave();
    bool OnLButtonDown(HWND h, int width, int height, int x, int y);
    int OnLButtonUp(int width, int height, int x, int y); // 0=none, 1=accept, 2=reject, 3=hostDisconnect, 4=hostChat

private:
    RECT BarRect(int width, int height) const;
    RECT AcceptBtnRect(int width, int height) const;
    RECT RejectBtnRect(int width, int height) const;
    RECT HostDisconnectBtnRect(int width, int height) const;
    RECT HostChatBtnRect(int width, int height) const;
    static bool InRect(const RECT& r, POINT p) { return PtInRect(&r, p) != 0; }

    IncomingBarMode m_mode = IncomingBarMode::Hidden;
    std::string m_fromRawId;
    std::wstring m_fromFormattedId;
    int m_hoverBtn = 0; // 0=none, 1=accept, 2=reject, 3=hostDisconnect, 4=hostChat
    int m_downBtn = 0;
};
