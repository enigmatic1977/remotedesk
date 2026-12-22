#include "ChatPanel.h"
#include "Icons.h"
#include "../core/Theme.h"
#include "../core/Localization.h"
#include "../core/ClipboardHelper.h"
#include "../core/SettingsStore.h"
#include <algorithm>
#include <cwchar>

namespace {
void WrapLines(HDC dc, const std::wstring& txt, int maxTextW,
               std::vector<std::pair<int, int>>& outRanges, int& outMaxW, int& outLineH) {
    outRanges.clear();
    outMaxW = 0;
    TEXTMETRICW tm{};
    GetTextMetricsW(dc, &tm);
    outLineH = tm.tmHeight;

    int n = static_cast<int>(txt.size());
    int pos = 0;
    while (pos < n) {
        if (txt[pos] == L'\r') { ++pos; continue; }
        if (txt[pos] == L'\n') {
            outRanges.push_back({ pos, 0 });
            ++pos;
            continue;
        }
        int endLine = pos;
        while (endLine < n && txt[endLine] != L'\r' && txt[endLine] != L'\n') ++endLine;
        int segLen = endLine - pos;

        int fit = 0;
        SIZE sz{};
        GetTextExtentExPointW(dc, txt.c_str() + pos, segLen, maxTextW, &fit, nullptr, &sz);
        if (fit <= 0) fit = 1;
        if (fit < segLen) {
            int brk = fit;
            while (brk > 0 && txt[pos + brk - 1] != L' ') --brk;
            if (brk > 0) fit = brk;
        }
        int drawLen = fit;
        while (drawLen > 0 && txt[pos + drawLen - 1] == L' ') --drawLen;
        if (drawLen == 0) drawLen = fit;

        SIZE lsz{};
        GetTextExtentPoint32W(dc, txt.c_str() + pos, drawLen, &lsz);
        if (lsz.cx > outMaxW) outMaxW = lsz.cx;
        outRanges.push_back({ pos, drawLen });

        pos += fit;
        while (pos < endLine && txt[pos] == L' ') ++pos;
        if (pos < n && txt[pos] == L'\r') ++pos;
        if (pos < n && txt[pos] == L'\n') ++pos;
    }
    if (outRanges.empty()) {
        outRanges.push_back({ 0, 0 });
    }
}
} // namespace

void ChatPanel::CreateControls(HWND parent, HINSTANCE hInst) {
    if (m_editChat) return;
    m_editFont = CreateFontW(-Theme::S(13), 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET,
        OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");
    m_editChat = CreateWindowExW(0, L"EDIT", L"",
        WS_CHILD | ES_LEFT | ES_AUTOHSCROLL,
        0, 0, 100, 24,
        parent, (HMENU)1010, hInst, nullptr);
    SendMessageW(m_editChat, WM_SETFONT, (WPARAM)m_editFont, TRUE);
    SendMessageW(m_editChat, EM_SETLIMITTEXT, 400, 0);

    HDC dc = GetDC(m_editChat);
    HGDIOBJ of = SelectObject(dc, m_editFont);
    TEXTMETRICW tm{};
    GetTextMetricsW(dc, &tm);
    SelectObject(dc, of);
    ReleaseDC(m_editChat, dc);
    m_cachedEditHeight = tm.tmHeight;
}

void ChatPanel::SetFullTabMode(bool full) {
    if (m_fullTab != full) {
        m_fullTab = full;
        if (full) m_activeTab = 0;
        m_resizing = false;
        m_hoverSplitter = false;
        SetRectEmpty(&m_lastEditRect);
    }
}

void ChatPanel::ApplyTheme() {
    if (m_editChat) InvalidateRect(m_editChat, nullptr, TRUE);
}

void ChatPanel::SetOpen(bool open) {
    m_open = open;
    if (!open && m_editChat && m_lastEditVis) {
        ShowWindow(m_editChat, SW_HIDE);
        m_lastEditVis = false;
    }
}

void ChatPanel::AddMessage(bool isSelf, const std::wstring& text) {
    if (text.empty()) return;
    m_messages.push_back(ChatMessage{ isSelf, text });
    if (m_messages.size() > 200) {
        m_messages.erase(m_messages.begin());
        if (m_selectedMsg >= 0) --m_selectedMsg;
    }
    m_scrollOffset = 0;
}

void ChatPanel::ClearMessages() {
    m_messages.clear();
    m_scrollOffset = 0;
    m_selectedMsg = -1;
    m_selAnchor = 0;
    m_selActive = 0;
    m_selectingText = false;
    m_cachedBubbles.clear();
}

void ChatPanel::SetUsbDevices(std::vector<UsbDeviceInfo> devices) {
    m_usbDevices = std::move(devices);
    m_usbScroll = 0;
    m_hoverUsbRow = -1;
    m_downUsbRow = -1;
}

void ChatPanel::AddUsbDebugLines(const std::vector<std::wstring>& lines) {
    for (const auto& l : lines) {
        if (m_usbDebugLines.size() >= 80) m_usbDebugLines.erase(m_usbDebugLines.begin());
        m_usbDebugLines.push_back(l);
    }
}

bool ChatPanel::HasAnyConnectingUsb() const {
    for (const auto& d : m_usbDevices) {
        if (d.connecting) return true;
    }
    return false;
}

RECT ChatPanel::UsbOptionsRect(int width, int height, int topY, int bottomY) const {
    RECT r = PanelRect(width, height, topY, bottomY);
    int headerH = HeaderHeight();
    int optH = Theme::S(52);
    return RECT{ r.left + 1, r.top + headerH, r.right, r.top + headerH + optH };
}

RECT ChatPanel::UsbDebugAreaRect(int width, int height, int topY, int bottomY) const {
    RECT r = PanelRect(width, height, topY, bottomY);
    int dbgH = Theme::S(105);
    int top = r.bottom - dbgH;
    int minTop = r.top + HeaderHeight() + Theme::S(100);
    if (top < minTop) top = r.bottom;
    return RECT{ r.left + 1, top, r.right, r.bottom };
}

RECT ChatPanel::UsbDebugCopyBtnRect(const RECT& dbgR) const {
    return RECT{ dbgR.right - Theme::S(68), dbgR.top + Theme::S(4), dbgR.right - Theme::S(8), dbgR.top + Theme::S(22) };
}

RECT ChatPanel::UsbListAreaRect(int width, int height, int topY, int bottomY) const {
    RECT opts = UsbOptionsRect(width, height, topY, bottomY);
    RECT dbg = UsbDebugAreaRect(width, height, topY, bottomY);
    return RECT{ opts.left, opts.bottom + 1, opts.right, dbg.top };
}

RECT ChatPanel::UsbFilterCheckRect(const RECT& optsR) const {
    int padX = Theme::S(10);
    return RECT{ optsR.left + padX, optsR.top + Theme::S(4), optsR.right - padX, optsR.top + Theme::S(25) };
}

RECT ChatPanel::UsbAutoCheckRect(const RECT& optsR) const {
    int padX = Theme::S(10);
    return RECT{ optsR.left + padX, optsR.top + Theme::S(27), optsR.right - padX, optsR.top + Theme::S(48) };
}

std::vector<int> ChatPanel::FilteredUsbIndices() const {
    std::vector<int> out;
    out.reserve(m_usbDevices.size());
    for (int i = 0; i < static_cast<int>(m_usbDevices.size()); ++i) {
        const auto& d = m_usbDevices[i];
        if (m_usbOnlyNew && !d.removable && !d.attached && !d.connecting) continue;
        out.push_back(i);
    }
    return out;
}

RECT ChatPanel::UsbRowRect(const RECT& area, int idx) const {
    int rowH = Theme::S(52);
    int top = area.top + Theme::S(6) + idx * rowH;
    return RECT{ area.left + Theme::S(8), top, area.right - Theme::S(8), top + rowH - Theme::S(6) };
}

RECT ChatPanel::UsbActionBtnRect(const RECT& rowR) const {
    int bw = Theme::S(30);
    int bh = Theme::S(28);
    int cy = (rowR.top + rowR.bottom) / 2;
    int right = rowR.right - Theme::S(8);
    return RECT{ right - bw, cy - bh / 2, right, cy + bh / 2 };
}

bool ChatPanel::TryTakeInputText(std::wstring& outText) {
    outText.clear();
    if (!m_editChat) return false;
    wchar_t buf[512] = { 0 };
    GetWindowTextW(m_editChat, buf, 511);
    std::wstring s = buf;
    size_t start = s.find_first_not_of(L" \t\r\n");
    if (start == std::wstring::npos) return false;
    size_t end = s.find_last_not_of(L" \t\r\n");
    outText = s.substr(start, end - start + 1);
    SetWindowTextW(m_editChat, L"");
    return !outText.empty();
}

int ChatPanel::HeaderHeight() const {
    return m_fullTab ? 0 : Theme::S(38);
}

int ChatPanel::WidthPx(int totalWindowWidth) const {
    int pw = Theme::S(m_panelWidth);
    int minW = Theme::S(MIN_PANEL_W);
    int maxW = Theme::S(MAX_PANEL_W);
    int halfWin = totalWindowWidth / 2;
    if (halfWin > minW && maxW > halfWin) maxW = halfWin;
    if (pw < minW) pw = minW;
    if (pw > maxW) pw = maxW;
    return pw;
}

RECT ChatPanel::PanelRect(int width, int height, int topY, int bottomY) const {
    (void)height;
    if (m_fullTab) {
        return RECT{ 0, topY, width, bottomY };
    }
    int pw = WidthPx(width);
    return RECT{ width - pw, topY, width, bottomY };
}

RECT ChatPanel::SplitterRect(int width, int height, int topY, int bottomY) const {
    if (m_fullTab) return RECT{ 0, 0, 0, 0 };
    RECT r = PanelRect(width, height, topY, bottomY);
    int pad = Theme::S(4);
    return RECT{ r.left - pad, topY, r.left + pad, bottomY };
}

RECT ChatPanel::TabRect(int width, int height, int topY, int bottomY, int index) const {
    if (m_fullTab) return RECT{ 0, 0, 0, 0 };
    RECT r = PanelRect(width, height, topY, bottomY);
    int headerH = HeaderHeight();
    int innerW = (r.right - r.left) - 1;
    int halfW = innerW / 2;
    int left = r.left + 1 + index * halfW;
    int right = (index == 1) ? r.right : (left + halfW);
    return RECT{ left, r.top, right, r.top + headerH };
}

RECT ChatPanel::SendBtnRect(int width, int height, int topY, int bottomY) const {
    RECT r = PanelRect(width, height, topY, bottomY);
    int inputAreaH = Theme::S(52);
    int pad = Theme::S(10);
    int btnW = Theme::S(92);
    return RECT{ r.right - pad - btnW, r.bottom - inputAreaH + pad, r.right - pad, r.bottom - pad };
}

RECT ChatPanel::LogAreaRect(int width, int height, int topY, int bottomY) const {
    RECT r = PanelRect(width, height, topY, bottomY);
    int headerH = HeaderHeight();
    int inputAreaH = Theme::S(52);
    int lineW = m_fullTab ? 0 : ((m_resizing || m_hoverSplitter) ? Theme::S(2) : 1);
    return RECT{ r.left + lineW, r.top + headerH, r.right, r.bottom - inputAreaH };
}

RECT ChatPanel::InputBoxRect(int width, int height, int topY, int bottomY) const {
    RECT r = PanelRect(width, height, topY, bottomY);
    RECT sb = SendBtnRect(width, height, topY, bottomY);
    int inputAreaH = Theme::S(52);
    int pad = Theme::S(10);
    int gap = Theme::S(8);
    return RECT{ r.left + pad, r.bottom - inputAreaH + pad, sb.left - gap, r.bottom - pad };
}

void ChatPanel::ClampScroll(int totalH, int viewH) {
    int maxScroll = totalH - viewH;
    if (maxScroll < 0) maxScroll = 0;
    if (m_scrollOffset < 0) m_scrollOffset = 0;
    if (m_scrollOffset > maxScroll) m_scrollOffset = maxScroll;
}

RECT ChatPanel::ScrollThumbRect(const RECT& logR, int totalH, int viewH) const {
    if (totalH <= viewH || viewH <= 0) return RECT{ 0, 0, 0, 0 };
    int pad = Theme::S(3);
    int thumbW = Theme::S(6);
    int trackTop = logR.top + Theme::S(4);
    int trackBot = logR.bottom - Theme::S(4);
    int trackH = trackBot - trackTop;
    if (trackH < Theme::S(20)) return RECT{ 0, 0, 0, 0 };

    int thumbH = MulDiv(trackH, viewH, totalH);
    if (thumbH < Theme::S(26)) thumbH = Theme::S(26);
    if (thumbH > trackH) thumbH = trackH;

    int maxScroll = totalH - viewH;
    int maxTop = trackH - thumbH;
    int offsetFromBottom = (maxScroll > 0) ? MulDiv(maxTop, m_scrollOffset, maxScroll) : 0;
    int thumbTop = trackBot - thumbH - offsetFromBottom;
    return RECT{ logR.right - pad - thumbW, thumbTop, logR.right - pad, thumbTop + thumbH };
}

void ChatPanel::ComputeLayout(HDC dc, int width, int height, int topY, int bottomY,
                              std::vector<BubbleLayout>& outBubbles, int& outTotalH, int& outViewH) const {
    outBubbles.clear();
    RECT logR = LogAreaRect(width, height, topY, bottomY);
    int padTop = Theme::S(10);
    int padBot = Theme::S(10);
    int padSide = Theme::S(12);
    int scrollReserve = Theme::S(12);
    int gap = Theme::S(7);
    outViewH = (logR.bottom - logR.top) - padTop - padBot;
    if (outViewH < 0) outViewH = 0;

    int innerW = (logR.right - logR.left) - padSide * 2 - scrollReserve;
    int maxBubbleW = MulDiv(innerW, 78, 100);
    if (maxBubbleW < Theme::S(80)) maxBubbleW = Theme::S(80);
    int padX = Theme::S(12);
    int padY = Theme::S(7);
    int maxTextW = maxBubbleW - padX * 2;
    if (maxTextW < Theme::S(40)) maxTextW = Theme::S(40);

    HFONT mf = CreateFontW(-Theme::S(13), 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET,
        OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");
    HGDIOBJ oMF = SelectObject(dc, mf);

    struct TempBubble {
        int bw = 0;
        int bh = 0;
        int lineH = 0;
        std::vector<std::pair<int, int>> ranges;
    };

    int totalH = 0;
    std::vector<TempBubble> temp(m_messages.size());
    for (size_t i = 0; i < m_messages.size(); ++i) {
        int maxW = 0, lineH = 0;
        WrapLines(dc, m_messages[i].text, maxTextW, temp[i].ranges, maxW, lineH);
        int textH = static_cast<int>(temp[i].ranges.size()) * lineH;
        int bw = maxW + Theme::S(4) + padX * 2;
        int bh = textH + padY * 2;
        if (bw < Theme::S(38)) bw = Theme::S(38);
        temp[i].bw = bw;
        temp[i].bh = bh;
        temp[i].lineH = lineH;
        totalH += bh + (i > 0 ? gap : 0);
    }

    SelectObject(dc, oMF);
    DeleteObject(mf);

    outTotalH = totalH;
    int maxScroll = totalH - outViewH;
    if (maxScroll < 0) maxScroll = 0;
    int effScroll = m_scrollOffset;
    if (effScroll < 0) effScroll = 0;
    if (effScroll > maxScroll) effScroll = maxScroll;

    int curY = (logR.bottom - padBot) + effScroll;
    if (totalH < outViewH) {
        curY = logR.bottom - padBot;
    }

    outBubbles.resize(m_messages.size());
    for (int i = static_cast<int>(m_messages.size()) - 1; i >= 0; --i) {
        int bw = temp[i].bw;
        int bh = temp[i].bh;
        RECT b{};
        if (m_messages[i].isSelf) {
            int right = logR.right - padSide - scrollReserve;
            b = RECT{ right - bw, curY - bh, right, curY };
        } else {
            int left = logR.left + padSide;
            b = RECT{ left, curY - bh, left + bw, curY };
        }
        outBubbles[i].msgIndex = i;
        outBubbles[i].rect = b;
        int ly = b.top + padY;
        for (const auto& rg : temp[i].ranges) {
            LineInfo li{};
            li.start = rg.first;
            li.len = rg.second;
            li.rect = RECT{ b.left + padX, ly, b.right - padX, ly + temp[i].lineH };
            outBubbles[i].lines.push_back(li);
            ly += temp[i].lineH;
        }
        curY -= bh + gap;
    }
}

int ChatPanel::HitCharInBubble(int msgIdx, int x, int y) const {
    if (msgIdx < 0 || msgIdx >= static_cast<int>(m_cachedBubbles.size())) return 0;
    const auto& bl = m_cachedBubbles[msgIdx];
    const auto& txt = m_messages[msgIdx].text;
    if (bl.lines.empty()) return 0;

    int lineIdx = 0;
    if (y < bl.lines.front().rect.top) {
        lineIdx = 0;
    } else if (y >= bl.lines.back().rect.bottom) {
        lineIdx = static_cast<int>(bl.lines.size()) - 1;
    } else {
        for (size_t i = 0; i < bl.lines.size(); ++i) {
            if (y >= bl.lines[i].rect.top && y < bl.lines[i].rect.bottom) {
                lineIdx = static_cast<int>(i);
                break;
            }
        }
    }

    const auto& li = bl.lines[lineIdx];
    if (x <= li.rect.left || li.len <= 0) return li.start;
    if (x >= li.rect.right) return li.start + li.len;

    HDC dc = m_editChat ? GetDC(m_editChat) : GetDC(nullptr);
    HFONT mf = CreateFontW(-Theme::S(13), 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET,
        OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");
    HGDIOBJ oMF = SelectObject(dc, mf);

    int fit = 0;
    SIZE sz{};
    int relX = x - li.rect.left;
    GetTextExtentExPointW(dc, txt.c_str() + li.start, li.len, relX, &fit, nullptr, &sz);
    if (fit < li.len) {
        SIZE prevSz{};
        SIZE nextSz{};
        GetTextExtentPoint32W(dc, txt.c_str() + li.start, fit, &prevSz);
        GetTextExtentPoint32W(dc, txt.c_str() + li.start, fit + 1, &nextSz);
        if (relX - prevSz.cx > nextSz.cx - relX) ++fit;
    }

    SelectObject(dc, oMF);
    DeleteObject(mf);
    ReleaseDC(m_editChat ? m_editChat : nullptr, dc);
    return li.start + fit;
}

std::wstring ChatPanel::SelectedText() const {
    if (m_selectedMsg < 0 || m_selectedMsg >= static_cast<int>(m_messages.size())) return L"";
    const auto& txt = m_messages[m_selectedMsg].text;
    int s0 = (std::min)(m_selAnchor, m_selActive);
    int s1 = (std::max)(m_selAnchor, m_selActive);
    if (s0 < 0) s0 = 0;
    if (s1 > static_cast<int>(txt.size())) s1 = static_cast<int>(txt.size());
    if (s1 > s0) return txt.substr(s0, s1 - s0);
    return txt;
}

void ChatPanel::SyncControls(HWND parent, bool viewActive, int width, int height, int topY, int bottomY) {
    (void)parent;
    if (!m_editChat) return;
    bool show = viewActive && m_open && (m_activeTab == 0) && (bottomY - topY > HeaderHeight() + Theme::S(56));
    if (!show) {
        if (m_lastEditVis) {
            ShowWindow(m_editChat, SW_HIDE);
            m_lastEditVis = false;
        }
        return;
    }

    RECT box = InputBoxRect(width, height, topY, bottomY);
    int editH = (m_cachedEditHeight > 0) ? m_cachedEditHeight : Theme::S(16);
    int ex = box.left + Theme::S(8);
    int ew = (box.right - box.left) - Theme::S(16);
    if (ew < 10) ew = 10;
    int ey = box.top + ((box.bottom - box.top) - editH) / 2;
    RECT targetEdit = { ex, ey, ex + ew, ey + editH };
    if (!EqualRect(&targetEdit, &m_lastEditRect)) {
        MoveWindow(m_editChat, ex, ey, ew, editH, TRUE);
        m_lastEditRect = targetEdit;
    }
    if (!m_lastEditVis) {
        ShowWindow(m_editChat, SW_SHOW);
        m_lastEditVis = true;
    }
}

LRESULT ChatPanel::OnCtlColorEdit(HDC edc) {
    const auto& col = Theme::Colors();
    SetTextColor(edc, col.text);
    SetBkColor(edc, col.input);
    if (!m_editBrush || m_editBrushColor != col.input) {
        if (m_editBrush) DeleteObject(m_editBrush);
        m_editBrush = CreateSolidBrush(col.input);
        m_editBrushColor = col.input;
    }
    return (LRESULT)m_editBrush;
}

void ChatPanel::Paint(HDC mem, int width, int height, int topY, int bottomY) const {
    if (!m_open) return;

    const auto& col = Theme::Colors();
    const auto& str = Localization::Strings();
    RECT r = PanelRect(width, height, topY, bottomY);

    Theme::FillRectColor(mem, r, col.card);
    if (!m_fullTab) {
        COLORREF lineCol = (m_resizing || m_hoverSplitter) ? col.accentHover : col.cardLine;
        int lineW = (m_resizing || m_hoverSplitter) ? Theme::S(2) : 1;
        Theme::FillRectColor(mem, RECT{ r.left, r.top, r.left + lineW, r.bottom }, lineCol);
    }

    int headerH = HeaderHeight();
    if (!m_fullTab) {
        RECT headerBottom = { r.left + 1, r.top + headerH - 1, r.right, r.top + headerH };
        Theme::FillRectColor(mem, headerBottom, col.cardLine);

        HFONT hf = CreateFontW(-Theme::S(13), 0, 0, 0, FW_SEMIBOLD, 0, 0, 0, DEFAULT_CHARSET,
            OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");
        HGDIOBJ oHF = SelectObject(mem, hf);
        SetBkMode(mem, TRANSPARENT);

        const wchar_t* tabLabels[2] = { str.chatTitle, str.usbTabTitle };
        for (int i = 0; i < 2; ++i) {
            RECT tr = TabRect(width, height, topY, bottomY, i);
            bool active = (i == m_activeTab);
            bool hover = (i == m_hoverTab);
            if (!active && hover) {
                Theme::FillRectColor(mem, RECT{ tr.left, tr.top, tr.right, tr.bottom - 1 }, col.hover);
            }
            COLORREF fg = active ? col.text : (hover ? col.text : col.mute);
            SetTextColor(mem, fg);

            SIZE sz{};
            GetTextExtentPoint32W(mem, tabLabels[i], static_cast<int>(wcslen(tabLabels[i])), &sz);
            int iconSz = Theme::S(16);
            int gap = Theme::S(7);
            int totalW = iconSz + gap + sz.cx;
            int startX = tr.left + ((tr.right - tr.left) - totalW) / 2;
            if (startX < tr.left + Theme::S(6)) startX = tr.left + Theme::S(6);
            int cy = (tr.top + tr.bottom) / 2;

            if (i == 0) Icons::DrawChat(mem, startX + iconSz / 2, cy, Theme::S(7), active ? col.accentHover : fg);
            else Icons::DrawUsb(mem, startX + iconSz / 2, cy, Theme::S(7), active ? col.accentHover : fg);

            RECT lr = { startX + iconSz + gap, tr.top, tr.right - Theme::S(4), tr.bottom };
            DrawTextW(mem, tabLabels[i], -1, &lr, DT_SINGLELINE | DT_VCENTER | DT_LEFT | DT_END_ELLIPSIS);

            if (active) {
                int lineH = Theme::S(2);
                Theme::FillRectColor(mem, RECT{ tr.left, tr.bottom - lineH, tr.right, tr.bottom }, col.accentHover);
            }
        }
        SelectObject(mem, oHF);
        DeleteObject(hf);
    }

    if (m_activeTab == 1) {
        RECT optsR = UsbOptionsRect(width, height, topY, bottomY);
        RECT chk1 = UsbFilterCheckRect(optsR);
        RECT chk2 = UsbAutoCheckRect(optsR);

        HFONT cf = CreateFontW(-Theme::S(11), 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET,
            OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");
        HGDIOBJ oCF = SelectObject(mem, cf);
        SetBkMode(mem, TRANSPARENT);

        auto drawChk = [&](const RECT& cr, bool checked, bool hovered, const wchar_t* label) {
            int boxSz = Theme::S(14);
            int bx = cr.left;
            int by = (cr.top + cr.bottom - boxSz) / 2;
            RECT box = { bx, by, bx + boxSz, by + boxSz };
            HBRUSH cb = CreateSolidBrush(checked ? col.accent : col.input);
            HPEN cp = CreatePen(PS_SOLID, 1, checked ? col.accent : (hovered ? col.accentHover : col.cardLine));
            HGDIOBJ ob = SelectObject(mem, cb);
            HGDIOBJ op = SelectObject(mem, cp);
            RoundRect(mem, box.left, box.top, box.right + 1, box.bottom + 1, Theme::S(3), Theme::S(3));
            SelectObject(mem, ob);
            SelectObject(mem, op);
            DeleteObject(cb);
            DeleteObject(cp);
            if (checked) {
                Icons::DrawCheck(mem, (box.left + box.right) / 2, (box.top + box.bottom) / 2, Theme::S(4), RGB(255, 255, 255));
            }
            SetTextColor(mem, hovered ? col.text : col.mute);
            RECT tr = { box.right + Theme::S(7), cr.top, cr.right, cr.bottom };
            DrawTextW(mem, label, -1, &tr, DT_SINGLELINE | DT_VCENTER | DT_LEFT | DT_END_ELLIPSIS);
        };
        drawChk(chk1, m_usbOnlyNew, m_hoverUsbFilter, str.usbFilterNewOnly);
        drawChk(chk2, m_usbAutoConnect, m_hoverUsbAuto, str.usbAutoConnectNew);
        SelectObject(mem, oCF);
        DeleteObject(cf);

        Theme::FillRectColor(mem, RECT{ optsR.left, optsR.bottom, optsR.right, optsR.bottom + 1 }, col.cardLine);

        RECT dbgR = UsbDebugAreaRect(width, height, topY, bottomY);
        if (dbgR.bottom > dbgR.top) {
            Theme::FillRectColor(mem, RECT{ dbgR.left, dbgR.top, dbgR.right, dbgR.top + 1 }, col.cardLine);
            Theme::FillRectColor(mem, RECT{ dbgR.left, dbgR.top + 1, dbgR.right, dbgR.bottom }, col.input);
            HFONT df = CreateFontW(-Theme::S(10), 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET,
                OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Consolas");
            HGDIOBJ oDF = SelectObject(mem, df);
            SetBkMode(mem, TRANSPARENT);
            SetTextColor(mem, col.mute);
            RECT hdrR = { dbgR.left + Theme::S(8), dbgR.top + Theme::S(4), dbgR.right - Theme::S(74), dbgR.top + Theme::S(22) };
            DrawTextW(mem, L"USB Debug", -1, &hdrR, DT_SINGLELINE | DT_VCENTER | DT_LEFT);

            RECT cbtn = UsbDebugCopyBtnRect(dbgR);
            Theme::FillRectColor(mem, cbtn, m_hoverUsbDbgCopy ? col.accentHover : col.cardLine);
            SetTextColor(mem, col.text);
            DrawTextW(mem, L"Copy", -1, &cbtn, DT_SINGLELINE | DT_VCENTER | DT_CENTER);

            int y = dbgR.top + Theme::S(24);
            int lineH = Theme::S(13);
            int maxLines = (dbgR.bottom - y - Theme::S(4)) / lineH;
            if (maxLines < 1) maxLines = 1;
            int startIdx = static_cast<int>(m_usbDebugLines.size()) - maxLines;
            if (startIdx < 0) startIdx = 0;
            for (int i = startIdx; i < static_cast<int>(m_usbDebugLines.size()); ++i) {
                RECT lr = { dbgR.left + Theme::S(8), y, dbgR.right - Theme::S(8), y + lineH };
                DrawTextW(mem, m_usbDebugLines[i].c_str(), -1, &lr, DT_SINGLELINE | DT_VCENTER | DT_LEFT | DT_END_ELLIPSIS);
                y += lineH;
            }
            SelectObject(mem, oDF);
            DeleteObject(df);
        }

        RECT area = UsbListAreaRect(width, height, topY, bottomY);
        std::vector<int> visIdx = FilteredUsbIndices();
        if (visIdx.empty()) {
            HFONT ef = CreateFontW(-Theme::S(12), 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET,
                OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");
            HGDIOBJ oEF = SelectObject(mem, ef);
            SetBkMode(mem, TRANSPARENT);
            SetTextColor(mem, col.mute);
            DrawTextW(mem, m_usbOnlyNew ? str.usbEmptyNew : str.usbEmpty, -1, &area, DT_WORDBREAK | DT_CENTER | DT_VCENTER);
            SelectObject(mem, oEF);
            DeleteObject(ef);
            return;
        }

        int savedDc = SaveDC(mem);
        IntersectClipRect(mem, area.left, area.top, area.right, area.bottom);
        HFONT nf = CreateFontW(-Theme::S(12), 0, 0, 0, FW_SEMIBOLD, 0, 0, 0, DEFAULT_CHARSET,
            OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");
        HFONT sf = CreateFontW(-Theme::S(11), 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET,
            OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");
        SetBkMode(mem, TRANSPARENT);

        int rowH = Theme::S(52);
        int maxVis = (area.bottom - area.top) / rowH + 1;
        for (int vi = 0; vi < maxVis; ++vi) {
            int pos = m_usbScroll + vi;
            if (pos < 0 || pos >= static_cast<int>(visIdx.size())) break;
            int idx = visIdx[pos];
            RECT rr = UsbRowRect(area, vi);
            if (rr.top >= area.bottom) break;

            const auto& dev = m_usbDevices[idx];
            HBRUSH rBr = CreateSolidBrush(col.input);
            HPEN rPen = CreatePen(PS_SOLID, 1, dev.attached ? RGB(34, 154, 78) : (dev.removable ? col.accent : col.cardLine));
            HGDIOBJ o1 = SelectObject(mem, rBr);
            HGDIOBJ o2 = SelectObject(mem, rPen);
            RoundRect(mem, rr.left, rr.top, rr.right + 1, rr.bottom + 1, Theme::S(8), Theme::S(8));
            SelectObject(mem, o1); SelectObject(mem, o2);
            DeleteObject(rBr); DeleteObject(rPen);

            int iconCx = rr.left + Theme::S(18);
            int iconCy = (rr.top + rr.bottom) / 2;
            Icons::DrawUsb(mem, iconCx, iconCy, Theme::S(7), dev.attached ? RGB(64, 196, 108) : (dev.removable ? col.accentHover : col.mute));

            RECT ab = UsbActionBtnRect(rr);
            int textLeft = rr.left + Theme::S(34);
            int textRight = ab.left - Theme::S(6);

            HGDIOBJ oNF = SelectObject(mem, nf);
            SetTextColor(mem, col.text);
            RECT r1 = { textLeft, rr.top + Theme::S(4), textRight, rr.bottom - Theme::S(4) };
            DrawTextW(mem, dev.name.c_str(), -1, &r1, DT_SINGLELINE | DT_VCENTER | DT_LEFT | DT_END_ELLIPSIS);
            SelectObject(mem, oNF);

            bool hovBtn = (m_hoverUsbRow == idx);
            bool downBtn = (m_downUsbRow == idx && hovBtn);
            if (downBtn) OffsetRect(&ab, 0, Theme::S(1));
            COLORREF bCol = col.accent;
            int iconState = 0;
            if (dev.attached) {
                bCol = hovBtn ? col.close : RGB(34, 154, 78);
                iconState = hovBtn ? 3 : 2;
            } else if (dev.connecting) {
                bCol = RGB(214, 146, 26);
                iconState = 1;
            } else {
                bCol = downBtn ? col.accentDown : (hovBtn ? col.accentHover : col.accent);
                iconState = 0;
            }
            HBRUSH bBr = CreateSolidBrush(bCol);
            HPEN np = (HPEN)GetStockObject(NULL_PEN);
            HGDIOBJ oB1 = SelectObject(mem, bBr);
            HGDIOBJ oB2 = SelectObject(mem, np);
            RoundRect(mem, ab.left, ab.top, ab.right + 1, ab.bottom + 1, Theme::S(6), Theme::S(6));
            SelectObject(mem, oB1); SelectObject(mem, oB2);
            DeleteObject(bBr);

            Icons::DrawUsbState(mem, (ab.left + ab.right) / 2, (ab.top + ab.bottom) / 2, Theme::S(6), RGB(255, 255, 255), iconState);
        }

        DeleteObject(nf);
        DeleteObject(sf);
        RestoreDC(mem, savedDc);
        return;
    }

    if (m_activeTab != 0) return;

    // Chat bubbles area (double-buffered, partial selection, themed scrollbar)
    RECT logR = LogAreaRect(width, height, topY, bottomY);
    if (logR.bottom > logR.top) {
        int totalH = 0;
        int viewH = 0;
        ComputeLayout(mem, width, height, topY, bottomY, m_cachedBubbles, totalH, viewH);
        const_cast<ChatPanel*>(this)->m_lastTotalH = totalH;
        const_cast<ChatPanel*>(this)->m_lastViewH = viewH;

        int savedDc = SaveDC(mem);
        IntersectClipRect(mem, logR.left, logR.top, logR.right, logR.bottom);

        HFONT mf = CreateFontW(-Theme::S(13), 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET,
            OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");
        HGDIOBJ oMF = SelectObject(mem, mf);
        SetBkMode(mem, TRANSPARENT);

        int s0 = (std::min)(m_selAnchor, m_selActive);
        int s1 = (std::max)(m_selAnchor, m_selActive);

        for (const auto& bl : m_cachedBubbles) {
            if (bl.rect.bottom < logR.top || bl.rect.top > logR.bottom) continue;
            const auto& msg = m_messages[bl.msgIndex];
            bool hasPartial = (bl.msgIndex == m_selectedMsg && s1 > s0);

            COLORREF bg = msg.isSelf ? col.accent : col.input;
            COLORREF border = msg.isSelf ? col.accent : col.cardLine;
            int penW = 1;

            HBRUSH br = CreateSolidBrush(bg);
            HPEN pen = CreatePen(PS_SOLID, penW, border);
            HGDIOBJ ob = SelectObject(mem, br);
            HGDIOBJ op = SelectObject(mem, pen);
            RoundRect(mem, bl.rect.left, bl.rect.top, bl.rect.right + 1, bl.rect.bottom + 1, Theme::S(10), Theme::S(10));
            SelectObject(mem, ob);
            SelectObject(mem, op);
            DeleteObject(br);
            DeleteObject(pen);

            COLORREF fg = msg.isSelf ? RGB(255, 255, 255) : col.text;
            for (const auto& li : bl.lines) {
                if (hasPartial) {
                    int lineEnd = li.start + li.len;
                    int hs0 = (std::max)(s0, li.start);
                    int hs1 = (std::min)(s1, lineEnd);
                    if (hs1 > hs0) {
                        SIZE sz0{}, sz1{};
                        GetTextExtentPoint32W(mem, msg.text.c_str() + li.start, hs0 - li.start, &sz0);
                        GetTextExtentPoint32W(mem, msg.text.c_str() + li.start, hs1 - li.start, &sz1);
                        RECT selR = { li.rect.left + sz0.cx, li.rect.top, li.rect.left + sz1.cx, li.rect.bottom };
                        COLORREF selBg = msg.isSelf ? RGB(255, 255, 255) : col.accent;
                        Theme::FillRectColor(mem, selR, selBg);
                    }
                }
                SetTextColor(mem, fg);
                if (!hasPartial) {
                    RECT lr = li.rect;
                    lr.right += Theme::S(4);
                    DrawTextW(mem, msg.text.c_str() + li.start, li.len, &lr, DT_SINGLELINE | DT_LEFT | DT_NOPREFIX);
                } else {
                    int lineEnd = li.start + li.len;
                    int hs0 = (std::max)(s0, li.start);
                    int hs1 = (std::min)(s1, lineEnd);
                    if (hs1 <= hs0) {
                        RECT lr = li.rect;
                        lr.right += Theme::S(4);
                        DrawTextW(mem, msg.text.c_str() + li.start, li.len, &lr, DT_SINGLELINE | DT_LEFT | DT_NOPREFIX);
                    } else {
                        int curX = li.rect.left;
                        if (hs0 > li.start) {
                            int preLen = hs0 - li.start;
                            SIZE sz{};
                            GetTextExtentPoint32W(mem, msg.text.c_str() + li.start, preLen, &sz);
                            RECT pr = { curX, li.rect.top, curX + sz.cx + 2, li.rect.bottom };
                            DrawTextW(mem, msg.text.c_str() + li.start, preLen, &pr, DT_SINGLELINE | DT_LEFT | DT_NOPREFIX);
                            curX += sz.cx;
                        }
                        {
                            int midLen = hs1 - hs0;
                            SIZE sz{};
                            GetTextExtentPoint32W(mem, msg.text.c_str() + hs0, midLen, &sz);
                            SetTextColor(mem, msg.isSelf ? col.accent : RGB(255, 255, 255));
                            RECT mr = { curX, li.rect.top, curX + sz.cx + 2, li.rect.bottom };
                            DrawTextW(mem, msg.text.c_str() + hs0, midLen, &mr, DT_SINGLELINE | DT_LEFT | DT_NOPREFIX);
                            curX += sz.cx;
                            SetTextColor(mem, fg);
                        }
                        if (hs1 < lineEnd) {
                            int postLen = lineEnd - hs1;
                            RECT pr = { curX, li.rect.top, li.rect.right + Theme::S(4), li.rect.bottom };
                            DrawTextW(mem, msg.text.c_str() + hs1, postLen, &pr, DT_SINGLELINE | DT_LEFT | DT_NOPREFIX);
                        }
                    }
                }
            }
        }

        SelectObject(mem, oMF);
        DeleteObject(mf);

        RECT thumb = ScrollThumbRect(logR, totalH, viewH);
        if (thumb.bottom > thumb.top) {
            COLORREF thumbCol = (m_draggingScroll || m_hoverThumb) ? col.mute : col.cardLine;
            HBRUSH sbBr = CreateSolidBrush(thumbCol);
            HPEN np = (HPEN)GetStockObject(NULL_PEN);
            HGDIOBJ ob = SelectObject(mem, sbBr);
            HGDIOBJ op = SelectObject(mem, np);
            RoundRect(mem, thumb.left, thumb.top, thumb.right + 1, thumb.bottom + 1, Theme::S(6), Theme::S(6));
            SelectObject(mem, ob);
            SelectObject(mem, op);
            DeleteObject(sbBr);
        }

        RestoreDC(mem, savedDc);
    }

    // Bottom input box + Send button (with transparent text mode and Send icon)
    int inputAreaH = Theme::S(52);
    if (r.bottom - (r.top + headerH) > inputAreaH) {
        int topLine = r.bottom - inputAreaH;
        Theme::FillRectColor(mem, RECT{ r.left + (m_fullTab ? 0 : 1), topLine, r.right, topLine + 1 }, col.cardLine);

        RECT box = InputBoxRect(width, height, topY, bottomY);
        HBRUSH bBr = CreateSolidBrush(col.input);
        HPEN bPen = CreatePen(PS_SOLID, 1, col.cardLine);
        HGDIOBJ ob = SelectObject(mem, bBr);
        HGDIOBJ op = SelectObject(mem, bPen);
        RoundRect(mem, box.left, box.top, box.right + 1, box.bottom + 1, Theme::S(6), Theme::S(6));
        SelectObject(mem, ob);
        SelectObject(mem, op);
        DeleteObject(bBr);
        DeleteObject(bPen);

        RECT sb = SendBtnRect(width, height, topY, bottomY);
        bool down = m_downSend && m_hoverSend;
        if (down) OffsetRect(&sb, 0, Theme::S(1));
        COLORREF sBg = down ? col.accentDown : (m_hoverSend ? col.accentHover : col.accent);
        HBRUSH sBr = CreateSolidBrush(sBg);
        HPEN np = (HPEN)GetStockObject(NULL_PEN);
        HGDIOBJ osb = SelectObject(mem, sBr);
        HGDIOBJ osp = SelectObject(mem, np);
        RoundRect(mem, sb.left, sb.top, sb.right + 1, sb.bottom + 1, Theme::S(6), Theme::S(6));
        SelectObject(mem, osb);
        SelectObject(mem, osp);
        DeleteObject(sBr);

        HFONT sf = CreateFontW(-Theme::S(13), 0, 0, 0, FW_SEMIBOLD, 0, 0, 0, DEFAULT_CHARSET,
            OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");
        HGDIOBJ oSF = SelectObject(mem, sf);
        SetBkMode(mem, TRANSPARENT);
        SetTextColor(mem, RGB(255, 255, 255));

        SIZE ssz{};
        GetTextExtentPoint32W(mem, str.btnSend, static_cast<int>(wcslen(str.btnSend)), &ssz);
        int iconR = Theme::S(5);
        int iconW = iconR * 2;
        int gap = Theme::S(6);
        int totalW = iconW + gap + ssz.cx;
        int startX = sb.left + ((sb.right - sb.left) - totalW) / 2;
        int cy = (sb.top + sb.bottom) / 2;
        Icons::DrawSend(mem, startX + iconR, cy, iconR, RGB(255, 255, 255));

        RECT tr = { startX + iconW + gap, sb.top, sb.right - Theme::S(4), sb.bottom };
        DrawTextW(mem, str.btnSend, -1, &tr, DT_SINGLELINE | DT_VCENTER | DT_LEFT);
        SelectObject(mem, oSF);
        DeleteObject(sf);
    }
}

bool ChatPanel::ContainsPoint(int width, int height, int topY, int bottomY, int x, int y) const {
    if (!m_open) return false;
    POINT p = { x, y };
    return InRect(PanelRect(width, height, topY, bottomY), p);
}

bool ChatPanel::IsOnSplitter(int width, int height, int topY, int bottomY, int x, int y) const {
    if (!m_open || m_fullTab) return false;
    POINT p = { x, y };
    return InRect(SplitterRect(width, height, topY, bottomY), p);
}

bool ChatPanel::IsClickableAt(int width, int height, int topY, int bottomY, int x, int y) const {
    if (!m_open) return false;
    POINT p = { x, y };
    if (!m_fullTab && (InRect(TabRect(width, height, topY, bottomY, 0), p) ||
                       InRect(TabRect(width, height, topY, bottomY, 1), p))) {
        return true;
    }
    if (m_activeTab == 0 && InRect(SendBtnRect(width, height, topY, bottomY), p)) {
        return true;
    }
    if (m_activeTab == 1) {
        RECT optsR = UsbOptionsRect(width, height, topY, bottomY);
        if (InRect(UsbFilterCheckRect(optsR), p) || InRect(UsbAutoCheckRect(optsR), p)) return true;
        RECT dbgR = UsbDebugAreaRect(width, height, topY, bottomY);
        if (dbgR.bottom > dbgR.top && InRect(UsbDebugCopyBtnRect(dbgR), p)) return true;
        RECT area = UsbListAreaRect(width, height, topY, bottomY);
        std::vector<int> visIdx = FilteredUsbIndices();
        int rowH = Theme::S(52);
        int maxVis = (area.bottom - area.top) / rowH + 1;
        for (int vi = 0; vi < maxVis; ++vi) {
            int pos = m_usbScroll + vi;
            if (pos < 0 || pos >= static_cast<int>(visIdx.size())) break;
            RECT rr = UsbRowRect(area, vi);
            if (rr.top >= area.bottom) break;
            if (InRect(UsbActionBtnRect(rr), p)) return true;
        }
    }
    return false;
}

bool ChatPanel::IsTextAt(int width, int height, int topY, int bottomY, int x, int y) const {
    if (!m_open || m_activeTab != 0) return false;
    POINT p = { x, y };
    RECT logR = LogAreaRect(width, height, topY, bottomY);
    if (!InRect(logR, p)) return false;
    for (const auto& bl : m_cachedBubbles) {
        if (bl.rect.bottom < logR.top || bl.rect.top > logR.bottom) continue;
        if (InRect(bl.rect, p)) return true;
    }
    return false;
}

bool ChatPanel::OnMouseWheel(int width, int height, int topY, int bottomY, int x, int y, short delta) {
    if (!m_open) return false;
    POINT p = { x, y };
    if (m_activeTab == 1) {
        RECT area = UsbListAreaRect(width, height, topY, bottomY);
        if (!InRect(area, p)) return false;
        std::vector<int> visIdx = FilteredUsbIndices();
        int rowH = Theme::S(52);
        int vis = (area.bottom - area.top) / rowH;
        if (vis < 1) vis = 1;
        int maxS = static_cast<int>(visIdx.size()) - vis;
        if (maxS < 0) maxS = 0;
        int prev = m_usbScroll;
        m_usbScroll += (delta > 0) ? -1 : 1;
        if (m_usbScroll < 0) m_usbScroll = 0;
        if (m_usbScroll > maxS) m_usbScroll = maxS;
        return m_usbScroll != prev;
    }
    if (m_activeTab != 0) return false;
    if (!InRect(LogAreaRect(width, height, topY, bottomY), p)) return false;
    int prev = m_scrollOffset;
    m_scrollOffset += (delta > 0) ? Theme::S(48) : -Theme::S(48);
    ClampScroll(m_lastTotalH, m_lastViewH);
    return m_scrollOffset != prev;
}

bool ChatPanel::OnMouseMove(int width, int height, int topY, int bottomY, int x, int y) {
    if (!m_open) return false;

    if (m_selectingText && m_selectedMsg >= 0) {
        int ch = HitCharInBubble(m_selectedMsg, x, y);
        if (ch != m_selActive) {
            m_selActive = ch;
            return true;
        }
        return false;
    }

    if (m_draggingScroll) {
        RECT logR = LogAreaRect(width, height, topY, bottomY);
        int trackH = (logR.bottom - logR.top) - Theme::S(8);
        int maxScroll = m_lastTotalH - m_lastViewH;
        if (trackH > 0 && maxScroll > 0) {
            int dy = m_dragStartY - y;
            m_scrollOffset = m_dragStartScroll + MulDiv(dy, maxScroll, trackH);
            ClampScroll(m_lastTotalH, m_lastViewH);
        }
        return true;
    }

    if (!m_fullTab && m_resizing) {
        int newPx = width - x;
        int newLogical = MulDiv(newPx, 96, Theme::Dpi);
        int maxLogical = MulDiv(width / 2, 96, Theme::Dpi);
        if (maxLogical > MAX_PANEL_W) maxLogical = MAX_PANEL_W;
        if (newLogical < MIN_PANEL_W) newLogical = MIN_PANEL_W;
        if (newLogical > maxLogical) newLogical = maxLogical;
        if (newLogical != m_panelWidth) {
            m_panelWidth = newLogical;
            return true;
        }
        return false;
    }

    POINT p = { x, y };
    bool hovSplit = !m_fullTab && InRect(SplitterRect(width, height, topY, bottomY), p);
    int hov = -1;
    bool hovSend = false;
    bool hovThumb = false;
    int hovUsb = -1;
    bool hovFlt = false;
    bool hovAuto = false;
    if (!hovSplit) {
        if (!m_fullTab && InRect(TabRect(width, height, topY, bottomY, 0), p)) hov = 0;
        else if (!m_fullTab && InRect(TabRect(width, height, topY, bottomY, 1), p)) hov = 1;
        else if (m_activeTab == 0 && InRect(SendBtnRect(width, height, topY, bottomY), p)) hovSend = true;
        else if (m_activeTab == 1) {
            RECT optsR = UsbOptionsRect(width, height, topY, bottomY);
            RECT dbgR = UsbDebugAreaRect(width, height, topY, bottomY);
            if (InRect(UsbFilterCheckRect(optsR), p)) hovFlt = true;
            else if (InRect(UsbAutoCheckRect(optsR), p)) hovAuto = true;
            else if (dbgR.bottom > dbgR.top && InRect(UsbDebugCopyBtnRect(dbgR), p)) m_hoverUsbDbgCopy = true;
            else {
                m_hoverUsbDbgCopy = false;
                RECT area = UsbListAreaRect(width, height, topY, bottomY);
                std::vector<int> visIdx = FilteredUsbIndices();
                int rowH = Theme::S(52);
                int maxVis = (area.bottom - area.top) / rowH + 1;
                for (int vi = 0; vi < maxVis; ++vi) {
                    int pos = m_usbScroll + vi;
                    if (pos < 0 || pos >= static_cast<int>(visIdx.size())) break;
                    RECT rr = UsbRowRect(area, vi);
                    if (rr.top >= area.bottom) break;
                    if (InRect(UsbActionBtnRect(rr), p)) {
                        hovUsb = visIdx[pos];
                        break;
                    }
                }
            }
        }
        else if (m_activeTab == 0) {
            RECT thumb = ScrollThumbRect(LogAreaRect(width, height, topY, bottomY), m_lastTotalH, m_lastViewH);
            InflateRect(&thumb, Theme::S(4), 0);
            hovThumb = (thumb.bottom > thumb.top) && InRect(thumb, p);
        }
    }
    bool changed = (hov != m_hoverTab) || (hovSplit != m_hoverSplitter) ||
                   (hovSend != m_hoverSend) || (hovThumb != m_hoverThumb) ||
                   (hovUsb != m_hoverUsbRow) || (hovFlt != m_hoverUsbFilter) || (hovAuto != m_hoverUsbAuto);
    m_hoverTab = hov;
    m_hoverSplitter = hovSplit;
    m_hoverSend = hovSend;
    m_hoverThumb = hovThumb;
    m_hoverUsbRow = hovUsb;
    m_hoverUsbFilter = hovFlt;
    m_hoverUsbAuto = hovAuto;
    return changed;
}

void ChatPanel::OnMouseLeave() {
    m_hoverTab = -1;
    m_hoverSplitter = false;
    m_hoverSend = false;
    m_hoverThumb = false;
    m_hoverUsbRow = -1;
    m_hoverUsbFilter = false;
    m_hoverUsbAuto = false;
}

bool ChatPanel::OnLButtonDown(HWND h, int width, int height, int topY, int bottomY, int x, int y) {
    if (!m_open) return false;
    POINT p = { x, y };
    if (!m_fullTab && InRect(SplitterRect(width, height, topY, bottomY), p)) {
        m_resizing = true;
        SetCapture(h);
        InvalidateRect(h, nullptr, FALSE);
        return true;
    }
    if (!m_fullTab) {
        for (int i = 0; i < 2; ++i) {
            if (InRect(TabRect(width, height, topY, bottomY, i), p)) {
                if (m_activeTab != i) {
                    m_activeTab = i;
                    InvalidateRect(h, nullptr, FALSE);
                }
                return true;
            }
        }
    }
    if (m_activeTab == 1) {
        RECT optsR = UsbOptionsRect(width, height, topY, bottomY);
        if (InRect(UsbFilterCheckRect(optsR), p)) {
            m_usbOnlyNew = !m_usbOnlyNew;
            m_usbScroll = 0;
            SettingsStore::SaveUsbOptions(m_usbOnlyNew, m_usbAutoConnect);
            InvalidateRect(h, nullptr, FALSE);
            return true;
        }
        if (InRect(UsbAutoCheckRect(optsR), p)) {
            m_usbAutoConnect = !m_usbAutoConnect;
            SettingsStore::SaveUsbOptions(m_usbOnlyNew, m_usbAutoConnect);
            InvalidateRect(h, nullptr, FALSE);
            return true;
        }
        RECT dbgR = UsbDebugAreaRect(width, height, topY, bottomY);
        if (dbgR.bottom > dbgR.top && InRect(UsbDebugCopyBtnRect(dbgR), p)) {
            std::wstring all;
            for (const auto& l : m_usbDebugLines) {
                if (!all.empty()) all += L"\r\n";
                all += l;
            }
            if (!all.empty()) ClipboardHelper::CopyText(h, all.c_str());
            return true;
        }
        RECT area = UsbListAreaRect(width, height, topY, bottomY);
        std::vector<int> visIdx = FilteredUsbIndices();
        int rowH = Theme::S(52);
        int maxVis = (area.bottom - area.top) / rowH + 1;
        for (int vi = 0; vi < maxVis; ++vi) {
            int pos = m_usbScroll + vi;
            if (pos < 0 || pos >= static_cast<int>(visIdx.size())) break;
            RECT rr = UsbRowRect(area, vi);
            if (rr.top >= area.bottom) break;
            if (InRect(UsbActionBtnRect(rr), p)) {
                m_downUsbRow = visIdx[pos];
                SetCapture(h);
                InvalidateRect(h, nullptr, FALSE);
                return true;
            }
        }
    }
    if (m_activeTab == 0 && InRect(SendBtnRect(width, height, topY, bottomY), p)) {
        m_downSend = true;
        SetCapture(h);
        InvalidateRect(h, nullptr, FALSE);
        return true;
    }
    if (m_activeTab == 0 && InRect(LogAreaRect(width, height, topY, bottomY), p)) {
        RECT thumb = ScrollThumbRect(LogAreaRect(width, height, topY, bottomY), m_lastTotalH, m_lastViewH);
        RECT hitThumb = thumb;
        InflateRect(&hitThumb, Theme::S(4), 0);
        if (thumb.bottom > thumb.top && InRect(hitThumb, p)) {
            m_draggingScroll = true;
            m_dragStartY = y;
            m_dragStartScroll = m_scrollOffset;
            SetCapture(h);
            InvalidateRect(h, nullptr, FALSE);
            return true;
        }
        int hitMsg = -1;
        for (const auto& bl : m_cachedBubbles) {
            if (InRect(bl.rect, p)) {
                hitMsg = bl.msgIndex;
                break;
            }
        }
        if (hitMsg >= 0) {
            m_selectedMsg = hitMsg;
            int ch = HitCharInBubble(hitMsg, x, y);
            m_selAnchor = ch;
            m_selActive = ch;
            m_selectingText = true;
            SetCapture(h);
            SetFocus(h);
        } else {
            m_selectedMsg = -1;
            m_selAnchor = 0;
            m_selActive = 0;
        }
        InvalidateRect(h, nullptr, FALSE);
        return true;
    }
    return false;
}

bool ChatPanel::TakeUsbAction(std::wstring& outInstanceId, bool& outAttach) {
    if (m_pendingUsbInstance.empty()) return false;
    outInstanceId = std::move(m_pendingUsbInstance);
    outAttach = m_pendingUsbAttach;
    m_pendingUsbInstance.clear();
    m_pendingUsbAttach = false;
    return true;
}

bool ChatPanel::OnLButtonUp(int width, int height, int topY, int bottomY, int x, int y) {
    m_resizing = false;
    m_draggingScroll = false;
    m_selectingText = false;
    bool sendClicked = false;
    POINT p = { x, y };
    if (m_downSend && m_open && m_activeTab == 0) {
        if (InRect(SendBtnRect(width, height, topY, bottomY), p)) {
            sendClicked = true;
        }
    }
    if (m_open && m_activeTab == 1 && m_downUsbRow >= 0 && m_downUsbRow < static_cast<int>(m_usbDevices.size())) {
        std::vector<int> visIdx = FilteredUsbIndices();
        int pos = -1;
        for (int i = 0; i < static_cast<int>(visIdx.size()); ++i) {
            if (visIdx[i] == m_downUsbRow) { pos = i; break; }
        }
        int vi = (pos >= 0) ? (pos - m_usbScroll) : -1;
        if (vi >= 0) {
            RECT area = UsbListAreaRect(width, height, topY, bottomY);
            RECT rr = UsbRowRect(area, vi);
            if (rr.top < area.bottom && InRect(UsbActionBtnRect(rr), p)) {
                m_pendingUsbInstance = m_usbDevices[m_downUsbRow].instanceId;
                // attached OR still connecting -> the click means "disconnect / cancel"
                m_pendingUsbAttach = !(m_usbDevices[m_downUsbRow].attached || m_usbDevices[m_downUsbRow].connecting);
            }
        }
    }
    m_downSend = false;
    m_downUsbRow = -1;
    return sendClicked;
}

bool ChatPanel::CopySelectedMessage(HWND h) const {
    std::wstring sel = SelectedText();
    if (sel.empty()) return false;
    ClipboardHelper::CopyText(h, sel.c_str());
    return true;
}

bool ChatPanel::OnRButtonUp(HWND h, int width, int height, int topY, int bottomY, int x, int y) {
    if (!m_open || m_activeTab != 0) return false;
    POINT p = { x, y };
    if (!InRect(LogAreaRect(width, height, topY, bottomY), p)) return false;

    int s0 = (std::min)(m_selAnchor, m_selActive);
    int s1 = (std::max)(m_selAnchor, m_selActive);
    if (s1 <= s0) {
        for (const auto& bl : m_cachedBubbles) {
            if (InRect(bl.rect, p)) {
                m_selectedMsg = bl.msgIndex;
                m_selAnchor = 0;
                m_selActive = 0;
                InvalidateRect(h, nullptr, FALSE);
                break;
            }
        }
    }

    HMENU menu = CreatePopupMenu();
    std::wstring sel = SelectedText();
    bool hasSel = !sel.empty();
    bool isTr = (Localization::CurrentLanguage() == Lang::Tr);
    if (hasSel) {
        AppendMenuW(menu, MF_STRING, 1, isTr ? L"Kopyala" : L"Copy");
    }
    if (!m_messages.empty()) {
        AppendMenuW(menu, MF_STRING, 2, isTr ? L"Tümünü Kopyala" : L"Copy All");
    }
    if (GetMenuItemCount(menu) == 0) {
        DestroyMenu(menu);
        return true;
    }

    POINT screenPt = p;
    ClientToScreen(h, &screenPt);
    int cmd = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON, screenPt.x, screenPt.y, 0, h, nullptr);
    DestroyMenu(menu);

    if (cmd == 1 && hasSel) {
        ClipboardHelper::CopyText(h, sel.c_str());
    } else if (cmd == 2 && !m_messages.empty()) {
        std::wstring all;
        for (size_t i = 0; i < m_messages.size(); ++i) {
            if (i > 0) all += L"\r\n";
            all += m_messages[i].text;
        }
        ClipboardHelper::CopyText(h, all.c_str());
    }
    return true;
}


