#pragma once

#ifndef UNICODE
#define UNICODE
#endif
#include <windows.h>
#include <string>

enum class ToastKind {
    Info = 0,
    Success,
    Error
};

class ToastPopup {
public:
    ~ToastPopup();

    void Init(HINSTANCE hInst);
    void Show(const std::wstring& title, const std::wstring& message, ToastKind kind);
    void Hide();

private:
    static LRESULT CALLBACK StaticWndProc(HWND h, UINT m, WPARAM wp, LPARAM lp);
    LRESULT WndProc(HWND h, UINT m, WPARAM wp, LPARAM lp);
    void Paint(HWND h, HDC dc) const;

    static constexpr UINT_PTR TIMER_HIDE = 1;
    HWND m_hwnd = nullptr;
    std::wstring m_title;
    std::wstring m_message;
    ToastKind m_kind = ToastKind::Info;
};
