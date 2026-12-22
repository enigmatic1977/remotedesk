#pragma once

#ifndef UNICODE
#define UNICODE
#endif
#include <windows.h>
#include <string>
#include <vector>
#include "../usb/UsbEnumerator.h"

struct ChatMessage {
    bool isSelf = false;
    std::wstring text;
};

class ChatPanel {
public:
    static constexpr int MIN_PANEL_W = 240;
    static constexpr int MAX_PANEL_W = 540;
    static constexpr UINT WM_CHAT_ENTER = WM_APP + 108;

    void CreateControls(HWND parent, HINSTANCE hInst);
    void SetOpen(bool open);
    bool IsOpen() const { return m_open; }
    void SetFullTabMode(bool full);
    bool IsFullTabMode() const { return m_fullTab; }
    void ApplyTheme();
    void Toggle() { m_open = !m_open; }
    void SetActiveTab(int tab) { m_activeTab = tab; }
    int ActiveTab() const { return m_activeTab; }
    void SetPanelWidth(int w) { if (w >= MIN_PANEL_W && w <= MAX_PANEL_W) m_panelWidth = w; }
    int RawWidth() const { return m_panelWidth; }
    int WidthPx(int totalWindowWidth) const;
    bool IsChatEdit(HWND hwnd) const { return m_editChat && hwnd == m_editChat; }
    bool IsChatLog(HWND hwnd) const { (void)hwnd; return false; }

    void AddMessage(bool isSelf, const std::wstring& text);
    void ClearMessages();
    void SetUsbDevices(std::vector<UsbDeviceInfo> devices);
    void AddUsbDebugLines(const std::vector<std::wstring>& lines);
    void ClearUsbDebugLines() { m_usbDebugLines.clear(); }
    void SetUsbOptions(bool hideStandard, bool autoConnect) { m_usbOnlyNew = hideStandard; m_usbAutoConnect = autoConnect; }
    bool IsUsbOnlyNew() const { return m_usbOnlyNew; }
    bool IsUsbAutoConnect() const { return m_usbAutoConnect; }
    bool HasAnyConnectingUsb() const;
    bool HasPendingUsbAction() const { return !m_pendingUsbInstance.empty(); }
    bool TakeUsbAction(std::wstring& outInstanceId, bool& outAttach);
    void RefreshLogText() {}
    bool TryTakeInputText(std::wstring& outText);
    void SyncControls(HWND parent, bool viewActive, int width, int height, int topY, int bottomY);
    LRESULT OnCtlColorEdit(HDC edc);
    LRESULT OnCtlColorStatic(HDC hdc) { (void)hdc; return 0; }

    RECT PanelRect(int width, int height, int topY, int bottomY) const;
    void Paint(HDC mem, int width, int height, int topY, int bottomY) const;

    bool IsClickableAt(int width, int height, int topY, int bottomY, int x, int y) const;
    bool IsTextAt(int width, int height, int topY, int bottomY, int x, int y) const;
    bool IsOnSplitter(int width, int height, int topY, int bottomY, int x, int y) const;
    bool IsResizing() const { return m_resizing; }
    bool ContainsPoint(int width, int height, int topY, int bottomY, int x, int y) const;
    bool OnMouseWheel(int width, int height, int topY, int bottomY, int x, int y, short delta);
    bool OnMouseMove(int width, int height, int topY, int bottomY, int x, int y);
    void OnMouseLeave();
    bool OnLButtonDown(HWND h, int width, int height, int topY, int bottomY, int x, int y);
    bool OnLButtonUp(int width, int height, int topY, int bottomY, int x, int y); // returns true if Send clicked
    bool OnRButtonUp(HWND h, int width, int height, int topY, int bottomY, int x, int y);
    bool CopySelectedMessage(HWND h) const;

private:
    struct LineInfo {
        int start = 0;
        int len = 0;
        RECT rect{};
    };
    struct BubbleLayout {
        int msgIndex = -1;
        RECT rect{};
        std::vector<LineInfo> lines;
    };

    int HeaderHeight() const;
    RECT SplitterRect(int width, int height, int topY, int bottomY) const;
    RECT TabRect(int width, int height, int topY, int bottomY, int index) const;
    RECT LogAreaRect(int width, int height, int topY, int bottomY) const;
    RECT InputBoxRect(int width, int height, int topY, int bottomY) const;
    RECT SendBtnRect(int width, int height, int topY, int bottomY) const;
    RECT UsbOptionsRect(int width, int height, int topY, int bottomY) const;
    RECT UsbListAreaRect(int width, int height, int topY, int bottomY) const;
    RECT UsbDebugAreaRect(int width, int height, int topY, int bottomY) const;
    RECT UsbDebugCopyBtnRect(const RECT& dbgR) const;
    RECT UsbFilterCheckRect(const RECT& optsR) const;
    RECT UsbAutoCheckRect(const RECT& optsR) const;
    RECT UsbRowRect(const RECT& area, int idx) const;
    RECT UsbActionBtnRect(const RECT& rowR) const;
    std::vector<int> FilteredUsbIndices() const;
    void ComputeLayout(HDC dc, int width, int height, int topY, int bottomY,
                       std::vector<BubbleLayout>& outBubbles, int& outTotalH, int& outViewH) const;
    int HitCharInBubble(int msgIdx, int x, int y) const;
    std::wstring SelectedText() const;
    RECT ScrollThumbRect(const RECT& logR, int totalH, int viewH) const;
    void ClampScroll(int totalH, int viewH);
    static bool InRect(const RECT& r, POINT p) { return PtInRect(&r, p) != 0; }

    HWND m_editChat = nullptr;
    HFONT m_editFont = nullptr;
    HBRUSH m_editBrush = nullptr;
    COLORREF m_editBrushColor = 0;
    int m_cachedEditHeight = 0;

    RECT m_lastEditRect{};
    bool m_lastEditVis = false;

    bool m_open = false;
    bool m_fullTab = false;
    int m_activeTab = 0; // 0 = Chat, 1 = USB Devices
    int m_hoverTab = -1;
    int m_panelWidth = 290;
    bool m_resizing = false;
    bool m_hoverSplitter = false;
    bool m_hoverSend = false;
    bool m_downSend = false;

    int m_scrollOffset = 0;
    int m_selectedMsg = -1;
    int m_selAnchor = 0;
    int m_selActive = 0;
    bool m_selectingText = false;
    bool m_draggingScroll = false;
    int m_dragStartY = 0;
    int m_dragStartScroll = 0;
    bool m_hoverThumb = false;
    int m_lastTotalH = 0;
    int m_lastViewH = 0;
    mutable std::vector<BubbleLayout> m_cachedBubbles;

    std::vector<ChatMessage> m_messages;
    std::vector<UsbDeviceInfo> m_usbDevices;
    int m_usbScroll = 0;
    int m_hoverUsbRow = -1;
    int m_downUsbRow = -1;
    bool m_usbOnlyNew = true;
    bool m_usbAutoConnect = true;
    bool m_hoverUsbFilter = false;
    bool m_hoverUsbAuto = false;
    bool m_hoverUsbDbgCopy = false;
    std::vector<std::wstring> m_usbDebugLines;
    std::wstring m_pendingUsbInstance;
    bool m_pendingUsbAttach = false;
};
