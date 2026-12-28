#include "SessionView.h"
#include "../media/FrameCodec.h"
#include "../media/VideoPacket.h"
#include "../core/Theme.h"
#include "../core/Localization.h"
#include "../media/ScreenCapture.h"
#include "../ui/Icons.h"
#include <cwchar>

SessionView::~SessionView() {
    ClearFrame();
}

void SessionView::ClearFrame() {
    m_waitKey = true;
    m_decoder.Close();
    m_lastSeq = 0;
    if (m_cachedBmp) {
        DeleteObject(m_cachedBmp);
        m_cachedBmp = nullptr;
    }
    m_cachedW = 0;
    m_cachedH = 0;
}

void SessionView::SetSession(const std::wstring& targetId, SessionState state) {
    m_targetId = targetId;
    m_state = state;
    m_qualMenuOpen = false;
    m_privacyActive = false;
    m_recording = false;
    m_chatPanel.ClearMessages();
    ClearFrame();
}

void SessionView::SetState(SessionState state) {
    m_state = state;
    if (state != SessionState::ConnectedP2P && state != SessionState::ConnectedRelay &&
        state != SessionState::PeerReconnecting && state != SessionState::Reconnecting) {
        m_qualMenuOpen = false;
        m_privacyActive = false;
        m_recording = false;
        m_chatPanel.SetOpen(false);
        ClearFrame();
    }
}

SessionView::FrameResult SessionView::ApplyFrames(const std::vector<std::vector<BYTE>>& packets) {
    FrameResult result;
    HDC screen = GetDC(nullptr);
    HDC canvas = CreateCompatibleDC(screen);
    HDC part = CreateCompatibleDC(screen);
    bool picture = false;
    size_t newest = 0;      // last video packet of the batch that carries a picture
    for (size_t i = 0; i < packets.size(); ++i) {
        if (packets[i].size() > sizeof(VideoHeader) && memcmp(packets[i].data(), "RDV1", 4) == 0) newest = i;
    }
    for (size_t index = 0; index < packets.size(); ++index) {
        const auto& packet = packets[index];
        VideoHeader vh{};
        if (packet.size() >= sizeof(vh) && memcmp(packet.data(), "RDV1", 4) == 0) {
            memcpy(&vh, packet.data(), sizeof(vh));
            if (m_lastSeq && vh.seq <= m_lastSeq && m_lastSeq - vh.seq < 1000) continue;
            const bool gap = !m_lastSeq || vh.seq != m_lastSeq + 1;
            m_lastSeq = vh.seq;
            const size_t size = packet.size() - sizeof(vh);
            if (gap && !(vh.flags & kVideoKey)) m_waitKey = true;
            if (vh.flags & kVideoKey) m_waitKey = false;
            if (m_waitKey) { result.needRefresh = true; continue; }
            if (!size) continue;
            if (++m_noPicture > 90) { result.codecFailed = true; m_noPicture = 0; }
            // decode every frame, convert only the newest one of this batch
            if (m_decoder.Decode(packet.data() + sizeof(vh), size, vh.width, vh.height, index == newest) && index == newest) {
                picture = true;
                m_noPicture = 0;
                m_pictureW = vh.width;
                m_pictureH = vh.height;
            }
            continue;
        }
        m_waitKey = true;
        FrameCodec::PacketHeader h{};
        if (packet.size() < sizeof(h)) continue;
        memcpy(&h, packet.data(), sizeof(h));
        // late UDP packet: it must not paint over newer content
        if (m_lastSeq && h.seq <= m_lastSeq && m_lastSeq - h.seq < 1000) continue;
        if (!FrameCodec::Parse(packet, h, [](const FrameCodec::RectHeader&, const uint8_t*) {})) continue;
        if (m_lastSeq && h.seq != m_lastSeq + 1) result.needRefresh = true;
        m_lastSeq = h.seq;
        if (!m_cachedBmp || m_cachedW != h.width || m_cachedH != h.height) {
            if (!h.rects) { result.needRefresh = true; continue; }
            if (m_cachedBmp) DeleteObject(m_cachedBmp);
            m_cachedBmp = CreateCompatibleBitmap(screen, h.width, h.height);
            if (!m_cachedBmp) continue;
            m_cachedW = h.width;
            m_cachedH = h.height;
            HGDIOBJ old = SelectObject(canvas, m_cachedBmp);
            PatBlt(canvas, 0, 0, h.width, h.height, BLACKNESS);
            SelectObject(canvas, old);
            if (!(h.flags & FrameCodec::kFull)) result.needRefresh = true;
        }
        HGDIOBJ old = SelectObject(canvas, m_cachedBmp);
        FrameCodec::Parse(packet, h, [&](const FrameCodec::RectHeader& r, const uint8_t* jpeg) {
            int w = 0, ht = 0;
            HBITMAP bmp = ScreenCapture::DecodeJpegToBitmap(jpeg, r.length, w, ht);
            if (!bmp) { result.needRefresh = true; return; }
            HGDIOBJ oldPart = SelectObject(part, bmp);
            BitBlt(canvas, r.x, r.y, r.w, r.h, part, 0, 0, SRCCOPY);
            SelectObject(part, oldPart);
            DeleteObject(bmp);
            result.changed = true;
        });
        SelectObject(canvas, old);
    }
    if (picture && m_decoder.Picture()) {
        BITMAPINFO bmi{};
        bmi.bmiHeader = { sizeof(BITMAPINFOHEADER), m_pictureW, -m_pictureH, 1, 32, BI_RGB, 0, 0, 0, 0, 0 };
        if (!m_cachedBmp || m_cachedW != m_pictureW || m_cachedH != m_pictureH) {
            if (m_cachedBmp) DeleteObject(m_cachedBmp);
            m_cachedBmp = CreateCompatibleBitmap(screen, m_pictureW, m_pictureH);
            m_cachedW = m_pictureW;
            m_cachedH = m_pictureH;
        }
        if (m_cachedBmp) {
            SetDIBits(screen, m_cachedBmp, 0, m_pictureH, m_decoder.Picture(), &bmi, DIB_RGB_COLORS);
            result.changed = true;
        }
    }
    DeleteDC(part);
    DeleteDC(canvas);
    ReleaseDC(nullptr, screen);
    return result;
}

bool SessionView::SnapshotJpeg(std::vector<BYTE>& outJpeg) const {
    if (!m_cachedBmp || m_cachedW <= 0 || m_cachedH <= 0) return false;
    std::vector<uint32_t> pixels(static_cast<size_t>(m_cachedW) * m_cachedH);
    BITMAPINFO bmi{};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = m_cachedW;
    bmi.bmiHeader.biHeight = -m_cachedH;
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    HDC screen = GetDC(nullptr);
    const bool ok = GetDIBits(screen, m_cachedBmp, 0, m_cachedH, pixels.data(), &bmi, DIB_RGB_COLORS) == m_cachedH;
    ReleaseDC(nullptr, screen);
    return ok && ScreenCapture::EncodeJpeg(pixels.data(), m_cachedW, m_cachedH, m_cachedW * 4, 85, outJpeg);
}

void SessionView::SetFullscreen(bool fullscreen) {
    m_fullscreen = fullscreen;
    m_fsBarVisible = true;
    m_qualMenuOpen = false;
    if (fullscreen) {
        m_chatPanel.SetOpen(false);
    }
}

void SessionView::SetFullscreenBarVisible(bool visible) {
    m_fsBarVisible = visible;
    if (!visible) m_qualMenuOpen = false;
}

const wchar_t* SessionView::StateLabel() const {
    const auto& str = Localization::Strings();
    switch (m_state) {
    case SessionState::WaitingApproval:  return str.sessionWaitingApproval;
    case SessionState::ConnectingP2P:    return str.sessionConnectingP2P;
    case SessionState::ConnectedP2P:     return str.sessionConnectedP2P;
    case SessionState::ConnectingRelay:  return str.sessionConnectingRelay;
    case SessionState::ConnectedRelay:   return str.sessionConnectedRelay;
    case SessionState::PeerOffline:      return str.sessionOffline;
    case SessionState::Rejected:         return str.sessionRejected;
    case SessionState::Reconnecting:     return str.sessionReconnecting;
    case SessionState::PeerReconnecting: return str.sessionPeerReconnecting;
    case SessionState::PeerClosed:       return str.sessionPeerClosed;
    default:                             return L"";
    }
}

COLORREF SessionView::StateColor() const {
    const auto& col = Theme::Colors();
    switch (m_state) {
    case SessionState::ConnectedP2P:
    case SessionState::ConnectedRelay:
        return col.greenHover;
    case SessionState::PeerOffline:
    case SessionState::Rejected:
    case SessionState::PeerClosed:
        return RGB(239, 68, 68);
    case SessionState::WaitingApproval:
    case SessionState::ConnectingP2P:
    case SessionState::ConnectingRelay:
    case SessionState::Reconnecting:
    case SessionState::PeerReconnecting:
        return col.accentHover;
    default:
        return col.mute;
    }
}

std::wstring SessionView::StatusBarText() const {
    if (m_state == SessionState::Idle || m_targetId.empty()) return L"";
    return m_targetId + L"  •  " + StateLabel();
}

RECT SessionView::CardRect(HWND h, int width, int height) const {
    (void)h;
    int cw = Theme::S(380);
    int ch = Theme::S(180);
    int topArea = Theme::S(Theme::BAR_H);
    int botArea = height - Theme::S(Theme::STATUSBAR_H);
    int left = (width - cw) / 2;
    if (left < Theme::S(24)) left = Theme::S(24);
    int top = topArea + ((botArea - topArea) - ch) / 2;
    if (top < topArea + Theme::S(24)) top = topArea + Theme::S(24);
    return RECT{ left, top, left + cw, top + ch };
}

RECT SessionView::DisconnectBtnRect(HWND h, int width, int height) const {
    bool isReconnecting = (m_state == SessionState::PeerReconnecting || m_state == SessionState::Reconnecting);
    if (m_cachedBmp && !isReconnecting) {
        return RECT{ 0, 0, 0, 0 };
    }
    RECT c = CardRect(h, width, height);
    int bw = Theme::S(48);
    int bh = Theme::S(40);
    int cx = (c.left + c.right) / 2;
    int bottom = c.bottom - Theme::S(20);
    return RECT{ cx - bw / 2, bottom - bh, cx + bw / 2, bottom };
}

int SessionView::MeasureIconTextBtnW(HWND h, const wchar_t* lbl) const {
    HDC dc = GetDC(h);
    HFONT bf = CreateFontW(-Theme::S(12), 0, 0, 0, FW_SEMIBOLD, 0, 0, 0, DEFAULT_CHARSET,
        OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");
    HGDIOBJ of = SelectObject(dc, bf);
    SIZE sz{};
    GetTextExtentPoint32W(dc, lbl, static_cast<int>(wcslen(lbl)), &sz);
    SelectObject(dc, of);
    DeleteObject(bf);
    ReleaseDC(h, dc);

    int iconSz = Theme::S(12);
    int iconGap = Theme::S(6);
    int padX = Theme::S(10);
    return padX * 2 + iconSz + iconGap + sz.cx;
}

RECT SessionView::ChatToggleBtnRect(HWND h, int width) const {
    bool isReconnecting = (m_state == SessionState::PeerReconnecting || m_state == SessionState::Reconnecting);
    if (!m_cachedBmp || isReconnecting) return RECT{ 0, 0, 0, 0 };
    if (m_fullscreen && !m_fsBarVisible) return RECT{ 0, 0, 0, 0 };

    const auto& str = Localization::Strings();
    if (m_panelToggleCachedLbl != str.btnPanel || m_panelToggleBtnW <= 0) {
        m_panelToggleBtnW = MeasureIconTextBtnW(h, str.btnPanel);
        m_panelToggleCachedLbl = str.btnPanel;
    }

    int barTop = m_fullscreen ? 0 : Theme::S(Theme::BAR_H);
    int barH = Theme::S(36);
    int bh = Theme::S(26);
    int right = width - Theme::S(10);
    int cy = barTop + barH / 2;
    return RECT{ right - m_panelToggleBtnW, cy - bh / 2, right, cy + bh / 2 };
}

RECT SessionView::PanelUsbBtnRect(HWND h, int width) const {
    RECT ct = ChatToggleBtnRect(h, width);
    if (ct.right <= ct.left) return RECT{ 0, 0, 0, 0 };
    const auto& str = Localization::Strings();
    if (m_panelUsbCachedLbl != str.usbTabTitle || m_panelUsbBtnW <= 0) {
        m_panelUsbBtnW = MeasureIconTextBtnW(h, str.usbTabTitle);
        m_panelUsbCachedLbl = str.usbTabTitle;
    }
    int right = ct.left - Theme::S(6);
    return RECT{ right - m_panelUsbBtnW, ct.top, right, ct.bottom };
}

RECT SessionView::PanelChatBtnRect(HWND h, int width) const {
    RECT ub = PanelUsbBtnRect(h, width);
    if (ub.right <= ub.left) return RECT{ 0, 0, 0, 0 };
    const auto& str = Localization::Strings();
    if (m_panelChatCachedLbl != str.chatTitle || m_panelChatBtnW <= 0) {
        m_panelChatBtnW = MeasureIconTextBtnW(h, str.chatTitle);
        m_panelChatCachedLbl = str.chatTitle;
    }
    int right = ub.left - Theme::S(6);
    return RECT{ right - m_panelChatBtnW, ub.top, right, ub.bottom };
}

RECT SessionView::PrivacyBtnRect(HWND h, int width) const {
    RECT pc = PanelChatBtnRect(h, width);
    if (pc.right <= pc.left) return RECT{ 0, 0, 0, 0 };
    const auto& str = Localization::Strings();
    if (m_privacyCachedLbl != str.btnPrivacy || m_privacyBtnW <= 0) {
        m_privacyBtnW = MeasureIconTextBtnW(h, str.btnPrivacy);
        m_privacyCachedLbl = str.btnPrivacy;
    }
    int right = pc.left - Theme::S(6);
    return RECT{ right - m_privacyBtnW, pc.top, right, pc.bottom };
}

RECT SessionView::FullscreenBtnRect(HWND h, int width) const {
    bool isReconnecting = (m_state == SessionState::PeerReconnecting || m_state == SessionState::Reconnecting);
    if (!m_cachedBmp || isReconnecting) return RECT{ 0, 0, 0, 0 };
    if (m_fullscreen && !m_fsBarVisible) return RECT{ 0, 0, 0, 0 };

    const auto& str = Localization::Strings();
    const wchar_t* lbl = m_fullscreen ? str.btnExitFullscreen : str.btnFullscreen;

    if (m_fsCachedLbl != lbl || m_fsBtnW <= 0) {
        m_fsBtnW = MeasureIconTextBtnW(h, lbl);
        m_fsCachedLbl = lbl;
    }

    RECT pv = PrivacyBtnRect(h, width);
    int right = pv.left - Theme::S(8);
    return RECT{ right - m_fsBtnW, pv.top, right, pv.bottom };
}

RECT SessionView::AudioBtnRect(HWND h, int width) const {
    RECT fb = FullscreenBtnRect(h, width);
    if (fb.right <= fb.left) return RECT{ 0, 0, 0, 0 };
    const auto& str = Localization::Strings();
    if (m_audioCachedLbl != str.btnAudio || m_audioBtnW <= 0) {
        m_audioBtnW = MeasureIconTextBtnW(h, str.btnAudio);
        m_audioCachedLbl = str.btnAudio;
    }
    int right = fb.left - Theme::S(6);
    return RECT{ right - m_audioBtnW, fb.top, right, fb.bottom };
}

RECT SessionView::RecordBtnRect(HWND h, int width) const {
    RECT ab = AudioBtnRect(h, width);
    if (ab.right <= ab.left) return RECT{ 0, 0, 0, 0 };
    const auto& str = Localization::Strings();
    const wchar_t* lbl = m_recording ? str.btnStopRecord : str.btnRecord;
    if (m_recordCachedLbl != lbl || m_recordBtnW <= 0) {
        m_recordBtnW = MeasureIconTextBtnW(h, lbl);
        m_recordCachedLbl = lbl;
    }
    int right = ab.left - Theme::S(6);
    return RECT{ right - m_recordBtnW, ab.top, right, ab.bottom };
}

void SessionView::EnsureQualityMeasured(HWND h) const {
    const auto& str = Localization::Strings();
    if (m_qualCachedLbl == str.qualityLabels[0] && m_qualBtnW > 0) return;

    HDC dc = GetDC(h);
    HFONT bf = CreateFontW(-Theme::S(12), 0, 0, 0, FW_SEMIBOLD, 0, 0, 0, DEFAULT_CHARSET,
        OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");
    HGDIOBJ of = SelectObject(dc, bf);
    int maxW = 0;
    for (int i = 0; i < 4; ++i) {
        SIZE sz{};
        GetTextExtentPoint32W(dc, str.qualityLabels[i], static_cast<int>(wcslen(str.qualityLabels[i])), &sz);
        if (sz.cx > maxW) maxW = sz.cx;
    }
    SelectObject(dc, of);
    DeleteObject(bf);
    ReleaseDC(h, dc);

    m_qualBtnW = maxW + Theme::S(44); // padding + chevron + checkmark room
    m_qualCachedLbl = str.qualityLabels[0];
}

RECT SessionView::QualityBtnRect(HWND h, int width) const {
    bool isReconnecting = (m_state == SessionState::PeerReconnecting || m_state == SessionState::Reconnecting);
    if (!m_cachedBmp || isReconnecting) return RECT{ 0, 0, 0, 0 };
    if (m_fullscreen && !m_fsBarVisible) return RECT{ 0, 0, 0, 0 };

    EnsureQualityMeasured(h);
    RECT rb = RecordBtnRect(h, width);
    int right = rb.left - Theme::S(8);
    return RECT{ right - m_qualBtnW, rb.top, right, rb.bottom };
}

RECT SessionView::QualityMenuRect(HWND h, int width) const {
    if (!m_qualMenuOpen) return RECT{ 0, 0, 0, 0 };
    RECT qb = QualityBtnRect(h, width);
    if (qb.right <= qb.left) return RECT{ 0, 0, 0, 0 };
    int itemH = Theme::S(28);
    int top = qb.bottom + Theme::S(4);
    int padY = Theme::S(4);
    return RECT{ qb.left, top, qb.right, top + itemH * 4 + padY * 2 };
}

RECT SessionView::QualityMenuItemRect(HWND h, int width, int index) const {
    RECT mr = QualityMenuRect(h, width);
    if (mr.right <= mr.left || index < 0 || index > 3) return RECT{ 0, 0, 0, 0 };
    int itemH = Theme::S(28);
    int padY = Theme::S(4);
    int top = mr.top + padY + index * itemH;
    return RECT{ mr.left + Theme::S(4), top, mr.right - Theme::S(4), top + itemH };
}

void SessionView::Paint(HWND h, HDC mem, int width, int height) const {
    const auto& col = Theme::Colors();
    const auto& str = Localization::Strings();
    bool isReconnecting = (m_state == SessionState::PeerReconnecting || m_state == SessionState::Reconnecting);

    if (m_cachedBmp && !isReconnecting) {
        int barTop = m_fullscreen ? 0 : Theme::S(Theme::BAR_H);
        int barH = Theme::S(36);
        int botArea = m_fullscreen ? height : (height - Theme::S(Theme::STATUSBAR_H));

        // Fast cached GDI bitmap draw (no JPEG decoding during WM_PAINT)
        int videoRight = m_chatPanel.IsOpen() ? (width - m_chatPanel.WidthPx(width)) : width;
        if (videoRight < 0) videoRight = 0;
        RECT videoArea = m_fullscreen
            ? RECT{ 0, 0, videoRight, height }
            : RECT{ 0, barTop + barH, videoRight, botArea };
        ScreenCapture::DrawBitmap(mem, videoArea, m_cachedBmp, m_cachedW, m_cachedH, col.tab, &m_drawnVideoRect);

        // Right-side docked chat panel
        if (m_chatPanel.IsOpen()) {
            int panelTop = (m_fullscreen && !m_fsBarVisible) ? 0 : (barTop + barH);
            m_chatPanel.Paint(mem, width, height, panelTop, botArea);
        }

        // In fullscreen, hide the top bar after timeout until mouse moves to the top
        if (m_fullscreen && !m_fsBarVisible) return;

        // Top session bar
        RECT topBar = { 0, barTop, width, barTop + barH };
        Theme::FillRectColor(mem, topBar, col.card);
        Theme::FillRectColor(mem, RECT{ 0, barTop + barH - 1, width, barTop + barH }, col.cardLine);

        HFONT ff = CreateFontW(-Theme::S(12), 0, 0, 0, FW_SEMIBOLD, 0, 0, 0, DEFAULT_CHARSET,
            OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");
        HGDIOBJ oFF = SelectObject(mem, ff);
        SetBkMode(mem, TRANSPARENT);

        // Quality label to the left of the dropdown
        RECT qb = QualityBtnRect(h, width);
        SIZE pfxSz{};
        GetTextExtentPoint32W(mem, str.qualityPrefix, static_cast<int>(wcslen(str.qualityPrefix)), &pfxSz);
        SetTextColor(mem, col.mute);
        RECT pfxRect = { qb.left - Theme::S(8) - pfxSz.cx, qb.top, qb.left - Theme::S(8), qb.bottom };
        DrawTextW(mem, str.qualityPrefix, -1, &pfxRect, DT_SINGLELINE | DT_VCENTER | DT_RIGHT);

        // Quality dropdown button on the right (left of Fullscreen)
        bool qDown = m_downQualBtn && m_hoverQualBtn;
        if (qDown) OffsetRect(&qb, 0, Theme::S(1));
        COLORREF qBg = (m_qualMenuOpen || m_hoverQualBtn) ? col.hover : col.input;
        HBRUSH qBr = CreateSolidBrush(qBg);
        HPEN qPen = CreatePen(PS_SOLID, 1, col.cardLine);
        HGDIOBJ oQB = SelectObject(mem, qBr);
        HGDIOBJ oQP = SelectObject(mem, qPen);
        RoundRect(mem, qb.left, qb.top, qb.right + 1, qb.bottom + 1, Theme::S(6), Theme::S(6));
        SelectObject(mem, oQB); SelectObject(mem, oQP);
        DeleteObject(qBr); DeleteObject(qPen);

        SetTextColor(mem, col.text);
        RECT qtr = { qb.left + Theme::S(10), qb.top, qb.right - Theme::S(22), qb.bottom };
        DrawTextW(mem, str.qualityLabels[m_quality], -1, &qtr, DT_SINGLELINE | DT_VCENTER | DT_LEFT);

        // Small downward chevron
        int ax = qb.right - Theme::S(12);
        int ay = (qb.top + qb.bottom) / 2;
        HPEN aPen = CreatePen(PS_SOLID, 1, col.mute);
        HGDIOBJ oAP = SelectObject(mem, aPen);
        MoveToEx(mem, ax - Theme::S(4), ay - Theme::S(2), nullptr);
        LineTo(mem, ax, ay + Theme::S(2));
        LineTo(mem, ax + Theme::S(4), ay - Theme::S(2));
        SelectObject(mem, oAP);
        DeleteObject(aPen);

        // Auto-sized Fullscreen button with icon
        RECT fb = FullscreenBtnRect(h, width);
        bool fsDown = m_downFullscreen && m_hoverFullscreen;
        if (fsDown) OffsetRect(&fb, 0, Theme::S(1));
        COLORREF fsBg = fsDown ? col.bar : (m_hoverFullscreen ? col.hover : col.input);
        HBRUSH fsBr = CreateSolidBrush(fsBg);
        HPEN fsPen = CreatePen(PS_SOLID, 1, col.cardLine);
        HGDIOBJ oFB = SelectObject(mem, fsBr);
        HGDIOBJ oFP = SelectObject(mem, fsPen);
        RoundRect(mem, fb.left, fb.top, fb.right + 1, fb.bottom + 1, Theme::S(6), Theme::S(6));
        SelectObject(mem, oFB); SelectObject(mem, oFP);
        DeleteObject(fsBr); DeleteObject(fsPen);

        int padX = Theme::S(10);
        int iconSz = Theme::S(12);
        int iconGap = Theme::S(6);
        int fcy = (fb.top + fb.bottom) / 2;
        Icons::DrawFullscreen(mem, fb.left + padX + iconSz / 2, fcy, Theme::S(5), col.text, m_fullscreen);

        SetTextColor(mem, col.text);
        const wchar_t* fsLbl = m_fullscreen ? str.btnExitFullscreen : str.btnFullscreen;
        RECT ftr = { fb.left + padX + iconSz + iconGap, fb.top, fb.right - padX, fb.bottom };
        DrawTextW(mem, fsLbl, -1, &ftr, DT_SINGLELINE | DT_VCENTER | DT_LEFT);

        // Audio toggle button (left of Fullscreen)
        {
            RECT ab = AudioBtnRect(h, width);
            bool aDown = m_downAudio && m_hoverAudio;
            if (aDown) OffsetRect(&ab, 0, Theme::S(1));
            COLORREF aBg = aDown ? col.bar : ((m_hoverAudio || m_audioEnabled) ? col.hover : col.input);
            HBRUSH aBr = CreateSolidBrush(aBg);
            HPEN aPen = CreatePen(PS_SOLID, 1, m_audioEnabled ? col.accentHover : col.cardLine);
            HGDIOBJ o1 = SelectObject(mem, aBr);
            HGDIOBJ o2 = SelectObject(mem, aPen);
            RoundRect(mem, ab.left, ab.top, ab.right + 1, ab.bottom + 1, Theme::S(6), Theme::S(6));
            SelectObject(mem, o1); SelectObject(mem, o2);
            DeleteObject(aBr); DeleteObject(aPen);
            int acy = (ab.top + ab.bottom) / 2;
            Icons::DrawAudio(mem, ab.left + padX + iconSz / 2, acy, Theme::S(6),
                m_audioEnabled ? col.accentHover : col.mute, !m_audioEnabled);
            SetTextColor(mem, col.text);
            RECT atr = { ab.left + padX + iconSz + iconGap, ab.top, ab.right - padX, ab.bottom };
            DrawTextW(mem, str.btnAudio, -1, &atr, DT_SINGLELINE | DT_VCENTER | DT_LEFT);
        }

        // Record session button (left of Audio)
        {
            RECT rb = RecordBtnRect(h, width);
            bool rDown = m_downRecord && m_hoverRecord;
            if (rDown) OffsetRect(&rb, 0, Theme::S(1));
            COLORREF rBg = rDown ? col.bar : (m_recording ? col.close : (m_hoverRecord ? col.hover : col.input));
            HBRUSH rBr = CreateSolidBrush(rBg);
            HPEN rPen = CreatePen(PS_SOLID, 1, m_recording ? col.close : col.cardLine);
            HGDIOBJ o1 = SelectObject(mem, rBr);
            HGDIOBJ o2 = SelectObject(mem, rPen);
            RoundRect(mem, rb.left, rb.top, rb.right + 1, rb.bottom + 1, Theme::S(6), Theme::S(6));
            SelectObject(mem, o1); SelectObject(mem, o2);
            DeleteObject(rBr); DeleteObject(rPen);
            int rcy = (rb.top + rb.bottom) / 2;
            COLORREF dotCol = m_recording ? RGB(255, 255, 255) : RGB(239, 68, 68);
            Icons::DrawRecord(mem, rb.left + padX + iconSz / 2, rcy, Theme::S(5), dotCol, m_recording);
            SetTextColor(mem, m_recording ? RGB(255, 255, 255) : col.text);
            const wchar_t* rLbl = m_recording ? str.btnStopRecord : str.btnRecord;
            RECT rtr = { rb.left + padX + iconSz + iconGap, rb.top, rb.right - padX, rb.bottom };
            DrawTextW(mem, rLbl, -1, &rtr, DT_SINGLELINE | DT_VCENTER | DT_LEFT);
        }

        // Privacy mode toggle button (left of Chat)
        {
            RECT pv = PrivacyBtnRect(h, width);
            bool pvDown = m_downPrivacy && m_hoverPrivacy;
            if (pvDown) OffsetRect(&pv, 0, Theme::S(1));
            COLORREF pvBg = pvDown ? col.bar : ((m_hoverPrivacy || m_privacyActive) ? col.hover : col.input);
            HBRUSH pvBr = CreateSolidBrush(pvBg);
            HPEN pvPen = CreatePen(PS_SOLID, 1, m_privacyActive ? col.accentHover : col.cardLine);
            HGDIOBJ o1 = SelectObject(mem, pvBr);
            HGDIOBJ o2 = SelectObject(mem, pvPen);
            RoundRect(mem, pv.left, pv.top, pv.right + 1, pv.bottom + 1, Theme::S(6), Theme::S(6));
            SelectObject(mem, o1); SelectObject(mem, o2);
            DeleteObject(pvBr); DeleteObject(pvPen);
            int vcy = (pv.top + pv.bottom) / 2;
            COLORREF fg = m_privacyActive ? col.accentHover : col.text;
            Icons::DrawPrivacy(mem, pv.left + padX + iconSz / 2, vcy, Theme::S(6), fg);
            SetTextColor(mem, col.text);
            RECT vtr = { pv.left + padX + iconSz + iconGap, pv.top, pv.right - padX, pv.bottom };
            DrawTextW(mem, str.btnPrivacy, -1, &vtr, DT_SINGLELINE | DT_VCENTER | DT_LEFT);
        }

        // Chat quick-open button (left of USB button)
        {
            RECT pc = PanelChatBtnRect(h, width);
            bool pcDown = m_downPanelChat && m_hoverPanelChat;
            if (pcDown) OffsetRect(&pc, 0, Theme::S(1));
            bool active = m_chatPanel.IsOpen() && m_chatPanel.ActiveTab() == 0;
            COLORREF pcBg = pcDown ? col.bar : ((m_hoverPanelChat || active) ? col.hover : col.input);
            HBRUSH pcBr = CreateSolidBrush(pcBg);
            HPEN pcPen = CreatePen(PS_SOLID, 1, active ? col.accentHover : col.cardLine);
            HGDIOBJ o1 = SelectObject(mem, pcBr);
            HGDIOBJ o2 = SelectObject(mem, pcPen);
            RoundRect(mem, pc.left, pc.top, pc.right + 1, pc.bottom + 1, Theme::S(6), Theme::S(6));
            SelectObject(mem, o1); SelectObject(mem, o2);
            DeleteObject(pcBr); DeleteObject(pcPen);
            int pcy = (pc.top + pc.bottom) / 2;
            COLORREF fg = active ? col.accentHover : col.text;
            Icons::DrawChat(mem, pc.left + padX + iconSz / 2, pcy, Theme::S(6), fg);
            SetTextColor(mem, col.text);
            RECT ptr = { pc.left + padX + iconSz + iconGap, pc.top, pc.right - padX, pc.bottom };
            DrawTextW(mem, str.chatTitle, -1, &ptr, DT_SINGLELINE | DT_VCENTER | DT_LEFT);
        }

        // USB Devices quick-open button (left of side panel toggle)
        {
            RECT ub = PanelUsbBtnRect(h, width);
            bool ubDown = m_downPanelUsb && m_hoverPanelUsb;
            if (ubDown) OffsetRect(&ub, 0, Theme::S(1));
            bool active = m_chatPanel.IsOpen() && m_chatPanel.ActiveTab() == 1;
            COLORREF ubBg = ubDown ? col.bar : ((m_hoverPanelUsb || active) ? col.hover : col.input);
            HBRUSH ubBr = CreateSolidBrush(ubBg);
            HPEN ubPen = CreatePen(PS_SOLID, 1, active ? col.accentHover : col.cardLine);
            HGDIOBJ o1 = SelectObject(mem, ubBr);
            HGDIOBJ o2 = SelectObject(mem, ubPen);
            RoundRect(mem, ub.left, ub.top, ub.right + 1, ub.bottom + 1, Theme::S(6), Theme::S(6));
            SelectObject(mem, o1); SelectObject(mem, o2);
            DeleteObject(ubBr); DeleteObject(ubPen);
            int ucy = (ub.top + ub.bottom) / 2;
            COLORREF fg = active ? col.accentHover : col.text;
            Icons::DrawUsb(mem, ub.left + padX + iconSz / 2, ucy, Theme::S(6), fg);
            SetTextColor(mem, col.text);
            RECT utr = { ub.left + padX + iconSz + iconGap, ub.top, ub.right - padX, ub.bottom };
            DrawTextW(mem, str.usbTabTitle, -1, &utr, DT_SINGLELINE | DT_VCENTER | DT_LEFT);
        }

        // Side panel toggle button (far right)
        RECT ct = ChatToggleBtnRect(h, width);
        bool ctDown = m_downChatToggle && m_hoverChatToggle;
        if (ctDown) OffsetRect(&ct, 0, Theme::S(1));
        COLORREF ctBg = ctDown ? col.bar : ((m_hoverChatToggle || m_chatPanel.IsOpen()) ? col.hover : col.input);
        HBRUSH ctBr = CreateSolidBrush(ctBg);
        HPEN ctPen = CreatePen(PS_SOLID, 1, col.cardLine);
        HGDIOBJ oCB = SelectObject(mem, ctBr);
        HGDIOBJ oCP = SelectObject(mem, ctPen);
        RoundRect(mem, ct.left, ct.top, ct.right + 1, ct.bottom + 1, Theme::S(6), Theme::S(6));
        SelectObject(mem, oCB); SelectObject(mem, oCP);
        DeleteObject(ctBr); DeleteObject(ctPen);
        int ccy = (ct.top + ct.bottom) / 2;
        Icons::DrawSidePanel(mem, ct.left + padX + iconSz / 2, ccy, Theme::S(6), col.text, m_chatPanel.IsOpen());
        SetTextColor(mem, col.text);
        RECT ctr = { ct.left + padX + iconSz + iconGap, ct.top, ct.right - padX, ct.bottom };
        DrawTextW(mem, str.btnPanel, -1, &ctr, DT_SINGLELINE | DT_VCENTER | DT_LEFT);

        // Dropdown menu overlay (when open)
        if (m_qualMenuOpen) {
            RECT mr = QualityMenuRect(h, width);
            RECT sh = mr;
            OffsetRect(&sh, 0, Theme::S(2));
            HBRUSH shBr = CreateSolidBrush(col.cardShadow);
            HPEN np = (HPEN)GetStockObject(NULL_PEN);
            HGDIOBJ oS1 = SelectObject(mem, shBr);
            HGDIOBJ oS2 = SelectObject(mem, np);
            RoundRect(mem, sh.left, sh.top, sh.right + 1, sh.bottom + 1, Theme::S(8), Theme::S(8));
            SelectObject(mem, oS1); SelectObject(mem, oS2);
            DeleteObject(shBr);

            HBRUSH mBr = CreateSolidBrush(col.card);
            HPEN mPen = CreatePen(PS_SOLID, 1, col.cardLine);
            HGDIOBJ oM1 = SelectObject(mem, mBr);
            HGDIOBJ oM2 = SelectObject(mem, mPen);
            RoundRect(mem, mr.left, mr.top, mr.right + 1, mr.bottom + 1, Theme::S(8), Theme::S(8));
            SelectObject(mem, oM1); SelectObject(mem, oM2);
            DeleteObject(mBr); DeleteObject(mPen);

            for (int i = 0; i < 4; ++i) {
                RECT ir = QualityMenuItemRect(h, width, i);
                bool hov = (i == m_hoverQualItem);
                bool sel = (i == m_quality);
                if (hov) {
                    HBRUSH hBr = CreateSolidBrush(col.hover);
                    HGDIOBJ oH1 = SelectObject(mem, hBr);
                    HGDIOBJ oH2 = SelectObject(mem, np);
                    RoundRect(mem, ir.left, ir.top, ir.right + 1, ir.bottom + 1, Theme::S(5), Theme::S(5));
                    SelectObject(mem, oH1); SelectObject(mem, oH2);
                    DeleteObject(hBr);
                }
                SetTextColor(mem, sel ? col.accentHover : col.text);
                RECT itr = { ir.left + Theme::S(8), ir.top, ir.right - Theme::S(22), ir.bottom };
                DrawTextW(mem, str.qualityLabels[i], -1, &itr, DT_SINGLELINE | DT_VCENTER | DT_LEFT);
                if (sel) {
                    Icons::DrawCheck(mem, ir.right - Theme::S(12), (ir.top + ir.bottom) / 2, Theme::S(4), col.accentHover);
                }
            }
        }

        SelectObject(mem, oFF);
        DeleteObject(ff);
        return;
    }

    if (m_cachedBmp && isReconnecting) {
        int barTop = m_fullscreen ? 0 : Theme::S(Theme::BAR_H);
        int botArea = m_fullscreen ? height : (height - Theme::S(Theme::STATUSBAR_H));
        RECT videoArea = { 0, barTop, width, botArea };
        ScreenCapture::DrawBitmap(mem, videoArea, m_cachedBmp, m_cachedW, m_cachedH, col.tab, nullptr);
        ScreenCapture::DrawDimOverlay(mem, videoArea, 165);
    }

    RECT card = CardRect(h, width, height);

    // Shadow
    RECT sh = card;
    OffsetRect(&sh, 0, Theme::S(1));
    HBRUSH shBr = CreateSolidBrush(col.cardShadow);
    HPEN shPen = (HPEN)GetStockObject(NULL_PEN);
    HGDIOBJ oB0 = SelectObject(mem, shBr);
    HGDIOBJ oP0 = SelectObject(mem, shPen);
    RoundRect(mem, sh.left, sh.top, sh.right + 1, sh.bottom + 1, Theme::S(Theme::CARD_R), Theme::S(Theme::CARD_R));
    SelectObject(mem, oB0); SelectObject(mem, oP0);
    DeleteObject(shBr);

    // Card background + border
    HBRUSH cardBr = CreateSolidBrush(col.card);
    HPEN cardPen = CreatePen(PS_SOLID, 1, col.cardLine);
    HGDIOBJ oB1 = SelectObject(mem, cardBr);
    HGDIOBJ oP1 = SelectObject(mem, cardPen);
    RoundRect(mem, card.left, card.top, card.right + 1, card.bottom + 1, Theme::S(Theme::CARD_R), Theme::S(Theme::CARD_R));
    SelectObject(mem, oB1); SelectObject(mem, oP1);
    DeleteObject(cardBr); DeleteObject(cardPen);

    // Target ID header
    HFONT idFont = CreateFontW(-Theme::S(22), 0, 0, 0, FW_SEMIBOLD, 0, 0, 0, DEFAULT_CHARSET,
        OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Consolas");
    HGDIOBJ oIF = SelectObject(mem, idFont);
    SetBkMode(mem, TRANSPARENT);
    SetTextColor(mem, col.text);
    RECT idRect = { card.left + Theme::S(18), card.top + Theme::S(22), card.right - Theme::S(18), card.top + Theme::S(54) };
    DrawTextW(mem, m_targetId.c_str(), -1, &idRect, DT_SINGLELINE | DT_VCENTER | DT_CENTER);
    SelectObject(mem, oIF);
    DeleteObject(idFont);

    HFONT sf = CreateFontW(-Theme::S(14), 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET,
        OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");
    HGDIOBJ oSF = SelectObject(mem, sf);
    SetTextColor(mem, StateColor());
    RECT stRect = { card.left + Theme::S(18), card.top + Theme::S(64), card.right - Theme::S(18), card.top + Theme::S(94) };
    DrawTextW(mem, StateLabel(), -1, &stRect, DT_SINGLELINE | DT_VCENTER | DT_CENTER);
    SelectObject(mem, oSF);
    DeleteObject(sf);

    // Red power (on/off) button
    RECT bp = DisconnectBtnRect(h, width, height);
    bool down = m_downDisconnect && m_hoverDisconnect;
    if (down) OffsetRect(&bp, 0, Theme::S(1));
    COLORREF btnCol = down ? RGB(175, 22, 36) : (m_hoverDisconnect ? RGB(232, 40, 56) : RGB(200, 35, 51));
    HBRUSH btnBr = CreateSolidBrush(btnCol);
    HPEN btnPen = (HPEN)GetStockObject(NULL_PEN);
    HGDIOBJ oB2 = SelectObject(mem, btnBr);
    HGDIOBJ oP2 = SelectObject(mem, btnPen);
    RoundRect(mem, bp.left, bp.top, bp.right + 1, bp.bottom + 1, Theme::S(8), Theme::S(8));
    SelectObject(mem, oB2); SelectObject(mem, oP2);
    DeleteObject(btnBr);

    Icons::DrawPower(mem, (bp.left + bp.right) / 2, (bp.top + bp.bottom) / 2, Theme::S(8), RGB(255, 255, 255));
}

bool SessionView::MapToRemoteClamped(int x, int y, uint16_t& outNormX, uint16_t& outNormY) const {
    const RECT& r = m_drawnVideoRect;
    if (r.right - r.left <= 1 || r.bottom - r.top <= 1) return false;
    const int cx = x < r.left ? r.left : (x >= r.right ? r.right - 1 : x);
    const int cy = y < r.top ? r.top : (y >= r.bottom ? r.bottom - 1 : y);
    return MapToRemote(cx, cy, outNormX, outNormY);
}

bool SessionView::MapToRemote(int x, int y, uint16_t& outNormX, uint16_t& outNormY) const {
    if (!m_cachedBmp || m_qualMenuOpen) return false;
    int w = m_drawnVideoRect.right - m_drawnVideoRect.left;
    int h = m_drawnVideoRect.bottom - m_drawnVideoRect.top;
    if (w <= 0 || h <= 0) return false;
    POINT p = { x, y };
    if (!PtInRect(&m_drawnVideoRect, p)) return false;

    double nx = static_cast<double>(x - m_drawnVideoRect.left) / w;
    double ny = static_cast<double>(y - m_drawnVideoRect.top) / h;
    if (nx < 0.0) nx = 0.0;
    if (nx > 1.0) nx = 1.0;
    if (ny < 0.0) ny = 0.0;
    if (ny > 1.0) ny = 1.0;
    outNormX = static_cast<uint16_t>(nx * 65535.0);
    outNormY = static_cast<uint16_t>(ny * 65535.0);
    return true;
}

bool SessionView::IsOnPanelSplitter(HWND h, int x, int y) const {
    if (!m_chatPanel.IsOpen()) return false;
    RECT rc;
    GetClientRect(h, &rc);
    int barTop = m_fullscreen ? 0 : Theme::S(Theme::BAR_H);
    int barH = Theme::S(36);
    int botArea = m_fullscreen ? rc.bottom : (rc.bottom - Theme::S(Theme::STATUSBAR_H));
    int panelTop = (m_fullscreen && !m_fsBarVisible) ? 0 : (barTop + barH);
    return m_chatPanel.IsResizing() || m_chatPanel.IsOnSplitter(rc.right, rc.bottom, panelTop, botArea, x, y);
}

bool SessionView::IsClickableAt(HWND h, int x, int y) const {
    RECT rc;
    GetClientRect(h, &rc);
    POINT p = { x, y };
    RECT db = DisconnectBtnRect(h, rc.right, rc.bottom);
    if (db.right > db.left && InRect(db, p)) return true;
    RECT fb = FullscreenBtnRect(h, rc.right);
    if (fb.right > fb.left && InRect(fb, p)) return true;
    RECT qb = QualityBtnRect(h, rc.right);
    if (qb.right > qb.left && InRect(qb, p)) return true;
    RECT ct = ChatToggleBtnRect(h, rc.right);
    if (ct.right > ct.left && InRect(ct, p)) return true;
    RECT pc = PanelChatBtnRect(h, rc.right);
    if (pc.right > pc.left && InRect(pc, p)) return true;
    RECT ub = PanelUsbBtnRect(h, rc.right);
    if (ub.right > ub.left && InRect(ub, p)) return true;
    RECT pv = PrivacyBtnRect(h, rc.right);
    if (pv.right > pv.left && InRect(pv, p)) return true;
    RECT ab = AudioBtnRect(h, rc.right);
    if (ab.right > ab.left && InRect(ab, p)) return true;
    RECT rb = RecordBtnRect(h, rc.right);
    if (rb.right > rb.left && InRect(rb, p)) return true;
    int barTop = m_fullscreen ? 0 : Theme::S(Theme::BAR_H);
    int barH = Theme::S(36);
    int botArea = m_fullscreen ? rc.bottom : (rc.bottom - Theme::S(Theme::STATUSBAR_H));
    int panelTop = (m_fullscreen && !m_fsBarVisible) ? 0 : (barTop + barH);
    if (m_chatPanel.IsClickableAt(rc.right, rc.bottom, panelTop, botArea, x, y)) return true;
    if (m_qualMenuOpen && InRect(QualityMenuRect(h, rc.right), p)) return true;
    return false;
}

bool SessionView::OnMouseMove(HWND h, int x, int y) {
    RECT rc;
    GetClientRect(h, &rc);
    POINT p = { x, y };
    RECT db = DisconnectBtnRect(h, rc.right, rc.bottom);
    bool hovD = (db.right > db.left) && InRect(db, p);
    RECT fb = FullscreenBtnRect(h, rc.right);
    bool hovF = (fb.right > fb.left) && InRect(fb, p);
    RECT qb = QualityBtnRect(h, rc.right);
    bool hovQ = (qb.right > qb.left) && InRect(qb, p);
    RECT ct = ChatToggleBtnRect(h, rc.right);
    bool hovC = (ct.right > ct.left) && InRect(ct, p);
    RECT pc = PanelChatBtnRect(h, rc.right);
    bool hovPC = (pc.right > pc.left) && InRect(pc, p);
    RECT ub = PanelUsbBtnRect(h, rc.right);
    bool hovPU = (ub.right > ub.left) && InRect(ub, p);
    RECT pv = PrivacyBtnRect(h, rc.right);
    bool hovPV = (pv.right > pv.left) && InRect(pv, p);
    RECT ab = AudioBtnRect(h, rc.right);
    bool hovAU = (ab.right > ab.left) && InRect(ab, p);
    RECT rb = RecordBtnRect(h, rc.right);
    bool hovRC = (rb.right > rb.left) && InRect(rb, p);

    int barTop = m_fullscreen ? 0 : Theme::S(Theme::BAR_H);
    int barH = Theme::S(36);
    int botArea = m_fullscreen ? rc.bottom : (rc.bottom - Theme::S(Theme::STATUSBAR_H));
    int panelTop = (m_fullscreen && !m_fsBarVisible) ? 0 : (barTop + barH);
    bool panelChanged = m_chatPanel.OnMouseMove(rc.right, rc.bottom, panelTop, botArea, x, y);

    int hovItem = -1;
    if (m_qualMenuOpen) {
        for (int i = 0; i < 4; ++i) {
            if (InRect(QualityMenuItemRect(h, rc.right, i), p)) {
                hovItem = i;
                break;
            }
        }
    }

    bool changed = panelChanged || (hovD != m_hoverDisconnect) || (hovF != m_hoverFullscreen) ||
                   (hovQ != m_hoverQualBtn) || (hovC != m_hoverChatToggle) ||
                   (hovPC != m_hoverPanelChat) || (hovPU != m_hoverPanelUsb) ||
                   (hovPV != m_hoverPrivacy) || (hovAU != m_hoverAudio) || (hovRC != m_hoverRecord) ||
                   (hovItem != m_hoverQualItem);
    m_hoverDisconnect = hovD;
    m_hoverFullscreen = hovF;
    m_hoverQualBtn = hovQ;
    m_hoverChatToggle = hovC;
    m_hoverPanelChat = hovPC;
    m_hoverPanelUsb = hovPU;
    m_hoverPrivacy = hovPV;
    m_hoverAudio = hovAU;
    m_hoverRecord = hovRC;
    m_hoverQualItem = hovItem;
    return changed;
}

void SessionView::OnMouseLeave() {
    m_hoverDisconnect = false;
    m_hoverFullscreen = false;
    m_hoverQualBtn = false;
    m_hoverChatToggle = false;
    m_hoverPanelChat = false;
    m_hoverPanelUsb = false;
    m_hoverPrivacy = false;
    m_hoverAudio = false;
    m_hoverRecord = false;
    m_hoverQualItem = -1;
    m_chatPanel.OnMouseLeave();
}

bool SessionView::OnLButtonDown(HWND h, int x, int y) {
    RECT rc;
    GetClientRect(h, &rc);
    POINT p = { x, y };
    RECT db = DisconnectBtnRect(h, rc.right, rc.bottom);
    if (db.right > db.left && InRect(db, p)) {
        m_downDisconnect = true;
        SetCapture(h);
        InvalidateRect(h, nullptr, FALSE);
        return true;
    }
    int barTop = m_fullscreen ? 0 : Theme::S(Theme::BAR_H);
    int barH = Theme::S(36);
    int botArea = m_fullscreen ? rc.bottom : (rc.bottom - Theme::S(Theme::STATUSBAR_H));
    int panelTop = (m_fullscreen && !m_fsBarVisible) ? 0 : (barTop + barH);
    if (m_chatPanel.OnLButtonDown(h, rc.right, rc.bottom, panelTop, botArea, x, y)) {
        return true;
    }
    RECT ct = ChatToggleBtnRect(h, rc.right);
    if (ct.right > ct.left && InRect(ct, p)) {
        m_qualMenuOpen = false;
        m_downChatToggle = true;
        SetCapture(h);
        InvalidateRect(h, nullptr, FALSE);
        return true;
    }
    RECT pc = PanelChatBtnRect(h, rc.right);
    if (pc.right > pc.left && InRect(pc, p)) {
        m_qualMenuOpen = false;
        m_downPanelChat = true;
        SetCapture(h);
        InvalidateRect(h, nullptr, FALSE);
        return true;
    }
    RECT ub = PanelUsbBtnRect(h, rc.right);
    if (ub.right > ub.left && InRect(ub, p)) {
        m_qualMenuOpen = false;
        m_downPanelUsb = true;
        SetCapture(h);
        InvalidateRect(h, nullptr, FALSE);
        return true;
    }
    RECT pv = PrivacyBtnRect(h, rc.right);
    if (pv.right > pv.left && InRect(pv, p)) {
        m_qualMenuOpen = false;
        m_downPrivacy = true;
        SetCapture(h);
        InvalidateRect(h, nullptr, FALSE);
        return true;
    }
    RECT ab = AudioBtnRect(h, rc.right);
    if (ab.right > ab.left && InRect(ab, p)) {
        m_qualMenuOpen = false;
        m_downAudio = true;
        SetCapture(h);
        InvalidateRect(h, nullptr, FALSE);
        return true;
    }
    RECT rb = RecordBtnRect(h, rc.right);
    if (rb.right > rb.left && InRect(rb, p)) {
        m_qualMenuOpen = false;
        m_downRecord = true;
        SetCapture(h);
        InvalidateRect(h, nullptr, FALSE);
        return true;
    }
    RECT fb = FullscreenBtnRect(h, rc.right);
    if (fb.right > fb.left && InRect(fb, p)) {
        m_qualMenuOpen = false;
        m_downFullscreen = true;
        SetCapture(h);
        InvalidateRect(h, nullptr, FALSE);
        return true;
    }
    RECT qb = QualityBtnRect(h, rc.right);
    if (qb.right > qb.left && InRect(qb, p)) {
        m_downQualBtn = true;
        SetCapture(h);
        InvalidateRect(h, nullptr, FALSE);
        return true;
    }
    if (m_qualMenuOpen) {
        if (InRect(QualityMenuRect(h, rc.right), p)) {
            SetCapture(h);
            return true;
        }
        m_qualMenuOpen = false;
        m_hoverQualItem = -1;
        InvalidateRect(h, nullptr, FALSE);
        return true;
    }
    return false;
}

int SessionView::OnLButtonUp(HWND h, int x, int y) {
    RECT rc;
    GetClientRect(h, &rc);
    POINT p = { x, y };
    int action = 0;

    RECT db = DisconnectBtnRect(h, rc.right, rc.bottom);
    if (m_downDisconnect && db.right > db.left && InRect(db, p)) {
        action = 1;
    } else if (m_downChatToggle) {
        RECT ct = ChatToggleBtnRect(h, rc.right);
        if (ct.right > ct.left && InRect(ct, p)) {
            m_chatPanel.Toggle();
        }
    } else if (m_downPanelChat) {
        RECT pc = PanelChatBtnRect(h, rc.right);
        if (pc.right > pc.left && InRect(pc, p)) {
            if (m_chatPanel.IsOpen() && m_chatPanel.ActiveTab() == 0) {
                m_chatPanel.SetOpen(false);
            } else {
                m_chatPanel.SetOpen(true);
                m_chatPanel.SetActiveTab(0);
            }
        }
    } else if (m_downPanelUsb) {
        RECT ub = PanelUsbBtnRect(h, rc.right);
        if (ub.right > ub.left && InRect(ub, p)) {
            if (m_chatPanel.IsOpen() && m_chatPanel.ActiveTab() == 1) {
                m_chatPanel.SetOpen(false);
            } else {
                m_chatPanel.SetOpen(true);
                m_chatPanel.SetActiveTab(1);
            }
        }
    } else if (m_downPrivacy) {
        RECT pv = PrivacyBtnRect(h, rc.right);
        if (pv.right > pv.left && InRect(pv, p)) {
            m_privacyActive = !m_privacyActive;
            action = 30;
        }
    } else if (m_downAudio) {
        RECT ab = AudioBtnRect(h, rc.right);
        if (ab.right > ab.left && InRect(ab, p)) {
            m_audioEnabled = !m_audioEnabled;
            action = 31;
        }
    } else if (m_downRecord) {
        RECT rb = RecordBtnRect(h, rc.right);
        if (rb.right > rb.left && InRect(rb, p)) {
            action = 32;
        }
    } else {
        RECT fb = FullscreenBtnRect(h, rc.right);
        if (m_downFullscreen && fb.right > fb.left && InRect(fb, p)) {
            action = 2;
        } else if (m_downQualBtn) {
            RECT qb = QualityBtnRect(h, rc.right);
            if (qb.right > qb.left && InRect(qb, p)) {
                m_qualMenuOpen = !m_qualMenuOpen;
            }
        } else if (m_qualMenuOpen) {
            for (int i = 0; i < 4; ++i) {
                if (InRect(QualityMenuItemRect(h, rc.right, i), p)) {
                    m_quality = i;
                    m_qualMenuOpen = false;
                    m_hoverQualItem = -1;
                    action = 10 + i;
                    break;
                }
            }
        }
    }
    int barTop = m_fullscreen ? 0 : Theme::S(Theme::BAR_H);
    int barH = Theme::S(36);
    int botArea = m_fullscreen ? rc.bottom : (rc.bottom - Theme::S(Theme::STATUSBAR_H));
    int panelTop = (m_fullscreen && !m_fsBarVisible) ? 0 : (barTop + barH);
    if (m_chatPanel.OnLButtonUp(rc.right, rc.bottom, panelTop, botArea, x, y)) {
        action = 20; // Send chat message clicked
    } else if (m_chatPanel.HasPendingUsbAction()) {
        action = 21; // USB attach/detach clicked
    }
    m_downDisconnect = false;
    m_downFullscreen = false;
    m_downQualBtn = false;
    m_downChatToggle = false;
    m_downPanelChat = false;
    m_downPanelUsb = false;
    m_downPrivacy = false;
    m_downAudio = false;
    m_downRecord = false;
    return action;
}
