#pragma once

#ifndef UNICODE
#define UNICODE
#endif
#include <windows.h>
#include <string>

class HomeView {
public:
    static constexpr UINT_PTR TIMER_COPY_FEEDBACK = 1;
    static constexpr UINT WM_ENTER_CONNECT = WM_APP + 106;
    static constexpr UINT WM_RENAME_COMMIT = WM_APP + 115;
    static constexpr UINT WM_RENAME_CANCEL = WM_APP + 116;

    void CreateControls(HWND parent, HINSTANCE hInst);
    void SetVisible(bool visible);
    bool IsOverlappedByRight(HWND parent, int rightBound) const;
    void SetServerInfo(bool online, const std::wstring& myId);
    void OnResize(HWND parent);
    void Paint(HWND parent, HDC mem) const;

    bool IsClickableAt(HWND parent, int x, int y) const;
    bool IsRemoteEdit(HWND hwnd) const { return m_editRemote && hwnd == m_editRemote; }
    bool IsRenameEdit(HWND hwnd) const { return m_editRename && hwnd == m_editRename; }
    void CommitRename(HWND parent);
    void CancelRename(HWND parent);
    bool TryGetConnectTarget(std::wstring& outFormattedId, std::string& outRawId) const;
    bool OnMouseMove(HWND parent, int x, int y);
    void OnMouseLeave();
    bool OnLButtonDown(HWND parent, int x, int y);
    void OnLButtonUp(HWND parent, int x, int y);
    bool OnLButtonDblClk(HWND parent, int x, int y);
    bool OnMouseWheel(HWND parent, int x, int y, short delta);
    void OnTimer(HWND parent, UINT_PTR timerId);
    bool OnCommand(HWND parent, WPARAM wp, LPARAM lp);
    LRESULT OnCtlColorEdit(HDC edc);
    bool TakeConnectRequest(std::wstring& outFormattedId, std::string& outRawId);

private:
    RECT Card1Rect(HWND h) const;
    RECT Card2Rect(HWND h) const;
    RECT Card3Rect(HWND h) const;
    RECT Card4Rect(HWND h) const;
    RECT Card5Rect(HWND h) const;
    RECT Card6Rect(HWND h) const;
    RECT Card7Rect(HWND h) const;
    RECT Card8Rect(HWND h) const;
    void PaintNewsCard(HDC mem, const RECT& card) const;
    void PaintChangelogCard(HDC mem, const RECT& card) const;
    void PaintSystemCard(HDC mem, const RECT& card) const;
    void PaintTipsCard(HDC mem, const RECT& card) const;
    RECT Card1TitleRect(HWND h) const;
    RECT Card2TitleRect(HWND h) const;
    RECT HistoryListRect(const RECT& card) const;
    RECT HistoryRowRect(const RECT& listR, int visIdx, bool hasScrollbar) const;
    RECT HistoryScrollThumbRect(const RECT& listR, int totalCount, int scrollIdx) const;
    RECT HistoryAutoBtnRect(const RECT& rowR) const;
    RECT HistoryRenameBtnRect(const RECT& rowR, bool isOutgoing) const;
    RECT HistoryConnectBtnRect(const RECT& rowR) const;
    RECT HistoryRemoveBtnRect(const RECT& rowR) const;
    void PaintHistoryCard(HDC mem, int cardIdx, const RECT& card, bool isOutgoing, const wchar_t* title,
                          int scrollIdx, int hoverRow, int hoverSub) const;
    void PaintHistoryTooltip(HWND h, HDC mem) const;
    RECT Input1Rect(HWND h) const;
    RECT Input2Rect(HWND h) const;
    RECT InlineCopyRect(HWND h) const;
    RECT InlineClearRect(HWND h) const;
    RECT CopyBtnRect(HWND h) const;
    RECT ConnectBtnRect(HWND h) const;

    void StartRename(HWND parent, bool isOutgoing, int rowIdx);
    void ApplyEditVAlign(HWND ed) const;
    void UpdateTooltip(HWND parent, const wchar_t* text);
    bool IsRemoteIdComplete() const;
    bool HasRemoteInput() const;
    bool IsCopyEnabled() const;
    static bool InRect(const RECT& r, POINT p) { return PtInRect(&r, p) != 0; }

    bool m_serverOnline = false;
    std::wstring m_myId;

    HWND m_editRemote = nullptr;
    HWND m_editRename = nullptr;
    HFONT m_renameFont = nullptr;
    bool m_renameOutgoing = true;
    std::string m_renameRawId;
    HWND m_tooltip = nullptr;
    const wchar_t* m_lastTip = nullptr;
    HFONT m_editFont = nullptr;
    HBRUSH m_editBrush = nullptr;
    COLORREF m_editBrushColor = 0;

    bool m_hoverCopy = false;
    bool m_hoverInlineCopy = false;
    bool m_hoverClear = false;
    bool m_hoverConnect = false;
    bool m_downCopy = false;
    bool m_downInlineCopy = false;
    bool m_downClear = false;
    bool m_downConnect = false;
    bool m_connectRequested = false;
    bool m_copied = false;
    int m_scrollOut = 0;
    int m_scrollIn = 0;
    int m_hoverHistCard = -1; // 0 = Outgoing, 1 = Incoming
    int m_hoverHistRow = -1;
    int m_hoverHistSub = 0;   // 0 = row, 1 = connect icon, 2 = remove icon, 3 = auto-accept icon
    int m_downHistCard = -1;
    int m_downHistRow = -1;
    int m_downHistSub = 0;
    int m_hoverScrollCard = -1; // -1 = none, 0 = Outgoing, 1 = Incoming
    int m_dragScrollCard = -1;
    int m_dragScrollStartY = 0;
    int m_dragScrollStartIdx = 0;
};
