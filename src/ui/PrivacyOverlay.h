#pragma once

#ifndef UNICODE
#define UNICODE
#endif
#include <windows.h>

class PrivacyOverlay {
public:
    static constexpr UINT WM_PRIVACY_OPEN_CHAT = WM_APP + 109;

    ~PrivacyOverlay();
    void Init(HINSTANCE hInst, HWND notifyHwnd);
    void Show();
    void Hide();
    bool IsVisible() const;
    void PlaceBelow(HWND topHwnd);
    void SetChatWindow(HWND chatHwnd);

private:
    static LRESULT CALLBACK StaticWndProc(HWND h, UINT m, WPARAM wp, LPARAM lp);
    static LRESULT CALLBACK StaticBtnProc(HWND h, UINT m, WPARAM wp, LPARAM lp);
    static void CALLBACK WinEventProc(HWINEVENTHOOK hook, DWORD event, HWND hwnd,
                                      LONG idObject, LONG idChild, DWORD idEventThread, DWORD dwmsEventTime);
    static LRESULT CALLBACK LlKeyboardProc(int code, WPARAM wp, LPARAM lp);
    static LRESULT CALLBACK LlMouseProc(int code, WPARAM wp, LPARAM lp);
    LRESULT WndProc(HWND h, UINT m, WPARAM wp, LPARAM lp);
    LRESULT BtnProc(HWND h, UINT m, WPARAM wp, LPARAM lp);
    RECT CardRect(int width, int height) const;
    RECT ChatBtnRect(int width, int height) const;
    void Paint(HWND h, HDC dc);
    void PaintButton(HWND h, HDC dc);
    void HideHostCursor();
    void RestoreHostCursor();
    void EnforceTopmost();

    static inline PrivacyOverlay* s_instance = nullptr;

    HINSTANCE m_hInst = nullptr;
    HWND m_notifyHwnd = nullptr;
    HWND m_hwnd = nullptr;
    HWND m_btnHwnd = nullptr;
    HWND m_chatTopHwnd = nullptr;
    HWINEVENTHOOK m_winEventHook = nullptr;
    HHOOK m_kbHook = nullptr;
    HHOOK m_mouseHook = nullptr;
    bool m_cursorHidden = false;
    bool m_tracking = false;
    bool m_hoverChat = false;
    bool m_downChat = false;
};
