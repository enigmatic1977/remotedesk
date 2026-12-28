#pragma once

#ifndef UNICODE
#define UNICODE
#endif
#include <windows.h>
#include <string>
#include <vector>
#include "../media/H264Codec.h"
#include "../net/ServerClient.h"
#include "../ui/ChatPanel.h"

class SessionView {
public:
    ~SessionView();

    ChatPanel& Panel() { return m_chatPanel; }
    const ChatPanel& Panel() const { return m_chatPanel; }
    void SetSession(const std::wstring& targetId, SessionState state);
    void SetState(SessionState state);
    struct FrameResult { bool changed = false; bool needRefresh = false; bool codecFailed = false; };
    FrameResult ApplyFrames(const std::vector<std::vector<BYTE>>& packets);
    bool SnapshotJpeg(std::vector<BYTE>& outJpeg) const;   // for the recorder
    void SetFullscreen(bool fullscreen);
    bool IsFullscreen() const { return m_fullscreen; }
    void SetFullscreenBarVisible(bool visible);
    bool IsFullscreenBarVisible() const { return m_fsBarVisible; }
    bool IsQualityMenuOpen() const { return m_qualMenuOpen; }
    void CloseQualityMenu() { m_qualMenuOpen = false; m_hoverQualItem = -1; }
    void Paint(HWND parent, HDC mem, int width, int height) const;
    std::wstring StatusBarText() const;
    bool HasVideoFrame() const { return m_cachedBmp != nullptr; }
    bool MapToRemoteClamped(int x, int y, uint16_t& outNormX, uint16_t& outNormY) const;
    bool MapToRemote(int x, int y, uint16_t& outNormX, uint16_t& outNormY) const;

    bool IsClickableAt(HWND parent, int x, int y) const;
    bool IsOnPanelSplitter(HWND parent, int x, int y) const;
    bool OnMouseMove(HWND parent, int x, int y);
    void OnMouseLeave();
    bool OnLButtonDown(HWND parent, int x, int y);
    int OnLButtonUp(HWND parent, int x, int y); // 0=none, 1=disconnect, 2=toggleFullscreen, 10..13=quality(0..3), 20=sendChat, 30=togglePrivacy, 31=toggleAudio, 32=toggleRecord
    int CurrentQuality() const { return m_quality; }
    void ApplyPreferences(bool audioEnabled, int quality, int panelWidth) {
        m_audioEnabled = audioEnabled;
        if (quality >= 0 && quality <= 3) m_quality = quality;
        m_chatPanel.SetPanelWidth(panelWidth);
    }
    bool IsPrivacyActive() const { return m_privacyActive; }
    bool IsAudioEnabled() const { return m_audioEnabled; }
    void SetRecording(bool rec) { m_recording = rec; }
    bool IsRecording() const { return m_recording; }
    int CachedWidth() const { return m_cachedW; }
    int CachedHeight() const { return m_cachedH; }

private:
    void ClearFrame();
    void EnsureQualityMeasured(HWND h) const;
    int MeasureIconTextBtnW(HWND h, const wchar_t* lbl) const;
    RECT CardRect(HWND h, int width, int height) const;
    RECT DisconnectBtnRect(HWND h, int width, int height) const;
    RECT FullscreenBtnRect(HWND h, int width) const;
    RECT AudioBtnRect(HWND h, int width) const;
    RECT RecordBtnRect(HWND h, int width) const;
    RECT PrivacyBtnRect(HWND h, int width) const;
    RECT PanelChatBtnRect(HWND h, int width) const;
    RECT PanelUsbBtnRect(HWND h, int width) const;
    RECT ChatToggleBtnRect(HWND h, int width) const;
    RECT QualityBtnRect(HWND h, int width) const;
    RECT QualityMenuRect(HWND h, int width) const;
    RECT QualityMenuItemRect(HWND h, int width, int index) const;
    const wchar_t* StateLabel() const;
    COLORREF StateColor() const;
    static bool InRect(const RECT& r, POINT p) { return PtInRect(&r, p) != 0; }

    std::wstring m_targetId;
    SessionState m_state = SessionState::Idle;
    uint32_t m_lastSeq = 0;
    H264Decoder m_decoder;
    bool m_waitKey = true;
    int m_noPicture = 0;        // video packets in a row that gave no picture
    int m_pictureW = 0, m_pictureH = 0;
    HBITMAP m_cachedBmp = nullptr;
    int m_cachedW = 0;
    int m_cachedH = 0;
    mutable RECT m_drawnVideoRect{};
    mutable int m_fsBtnW = 0;
    mutable const wchar_t* m_fsCachedLbl = nullptr;
    mutable int m_qualBtnW = 0;
    mutable const wchar_t* m_qualCachedLbl = nullptr;
    mutable int m_panelChatBtnW = 0;
    mutable const wchar_t* m_panelChatCachedLbl = nullptr;
    mutable int m_panelUsbBtnW = 0;
    mutable const wchar_t* m_panelUsbCachedLbl = nullptr;
    mutable int m_panelToggleBtnW = 0;
    mutable const wchar_t* m_panelToggleCachedLbl = nullptr;
    mutable int m_privacyBtnW = 0;
    mutable const wchar_t* m_privacyCachedLbl = nullptr;
    mutable int m_audioBtnW = 0;
    mutable const wchar_t* m_audioCachedLbl = nullptr;
    mutable int m_recordBtnW = 0;
    mutable const wchar_t* m_recordCachedLbl = nullptr;
    int m_quality = 1; // 0=Low, 1=Medium, 2=High, 3=Ultra
    bool m_qualMenuOpen = false;
    bool m_hoverQualBtn = false;
    bool m_downQualBtn = false;
    int m_hoverQualItem = -1;
    bool m_fullscreen = false;
    bool m_fsBarVisible = true;
    bool m_hoverDisconnect = false;
    bool m_downDisconnect = false;
    bool m_hoverFullscreen = false;
    bool m_downFullscreen = false;
    bool m_hoverChatToggle = false;
    bool m_downChatToggle = false;
    bool m_hoverPanelChat = false;
    bool m_downPanelChat = false;
    bool m_hoverPanelUsb = false;
    bool m_downPanelUsb = false;
    bool m_privacyActive = false;
    bool m_hoverPrivacy = false;
    bool m_downPrivacy = false;
    bool m_audioEnabled = true;
    bool m_hoverAudio = false;
    bool m_downAudio = false;
    bool m_recording = false;
    bool m_hoverRecord = false;
    bool m_downRecord = false;
    ChatPanel m_chatPanel;
};
