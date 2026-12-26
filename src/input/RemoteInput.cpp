#include "RemoteInput.h"
#include <atomic>
#include <string>
#include "../core/SessionLog.h"

namespace {
std::atomic<ULONGLONG> g_lastInjectTick{ 0 };
std::atomic<int> g_held{ 0 };   // buttons the remote side holds down: 1 left, 2 right, 4 middle

// SendInput works with physical buttons: undo the "swap left and right" mouse setting
DWORD ButtonFlag(int bit, bool down) {
    if (GetSystemMetrics(SM_SWAPBUTTON) && bit != 4) bit ^= 3;
    if (bit == 1) return down ? MOUSEEVENTF_LEFTDOWN : MOUSEEVENTF_LEFTUP;
    if (bit == 2) return down ? MOUSEEVENTF_RIGHTDOWN : MOUSEEVENTF_RIGHTUP;
    return down ? MOUSEEVENTF_MIDDLEDOWN : MOUSEEVENTF_MIDDLEUP;
}
}

ULONGLONG RemoteInput::LastInjectTick() {
    return g_lastInjectTick.load();
}

void RemoteInput::ReleaseAllModifiers() {
    const int held = g_held.exchange(0);
    for (int bit = 1; bit <= 4; bit <<= 1) {
        if (!(held & bit)) continue;
        INPUT up{};
        up.type = INPUT_MOUSE;
        up.mi.dwFlags = ButtonFlag(bit, false);
        SendInput(1, &up, sizeof(INPUT));
    }
    static const WORD kMods[] = {
        VK_MENU, VK_LMENU, VK_RMENU,
        VK_CONTROL, VK_LCONTROL, VK_RCONTROL,
        VK_SHIFT, VK_LSHIFT, VK_RSHIFT,
        VK_LWIN, VK_RWIN
    };
    INPUT inputs[sizeof(kMods) / sizeof(kMods[0])]{};
    int count = 0;
    for (WORD vk : kMods) {
        if (GetAsyncKeyState(vk) & 0x8000) {
            inputs[count].type = INPUT_KEYBOARD;
            inputs[count].ki.wVk = vk;
            inputs[count].ki.wScan = static_cast<WORD>(MapVirtualKeyW(vk, MAPVK_VK_TO_VSC));
            inputs[count].ki.dwFlags = KEYEVENTF_KEYUP;
            if (vk == VK_RCONTROL || vk == VK_RMENU || vk == VK_LWIN || vk == VK_RWIN) {
                inputs[count].ki.dwFlags |= KEYEVENTF_EXTENDEDKEY;
            }
            ++count;
        }
    }
    if (count > 0) {
        SendInput(count, inputs, sizeof(INPUT));
    }
}

void RemoteInput::Inject(const RemoteInputEvent& ev) {
    g_lastInjectTick.store(GetTickCount64());
    INPUT in{};
    RemoteInputType t = static_cast<RemoteInputType>(ev.type);

    if (t == RemoteInputType::KeyDown || t == RemoteInputType::KeyUp) {
        in.type = INPUT_KEYBOARD;
        in.ki.wVk = ev.vk;
        in.ki.wScan = static_cast<WORD>(MapVirtualKeyW(ev.vk, MAPVK_VK_TO_VSC));
        in.ki.dwFlags = (t == RemoteInputType::KeyUp) ? KEYEVENTF_KEYUP : 0;
        if (ev.vk == VK_LEFT || ev.vk == VK_RIGHT || ev.vk == VK_UP || ev.vk == VK_DOWN ||
            ev.vk == VK_HOME || ev.vk == VK_END || ev.vk == VK_PRIOR || ev.vk == VK_NEXT ||
            ev.vk == VK_INSERT || ev.vk == VK_DELETE || ev.vk == VK_RCONTROL || ev.vk == VK_RMENU) {
            in.ki.dwFlags |= KEYEVENTF_EXTENDEDKEY;
        }
        SendInput(1, &in, sizeof(INPUT));
        return;
    }

    in.type = INPUT_MOUSE;
    in.mi.dx = static_cast<LONG>(ev.x);
    in.mi.dy = static_cast<LONG>(ev.y);
    in.mi.dwFlags = MOUSEEVENTF_ABSOLUTE;

    switch (t) {
    case RemoteInputType::MouseMove:
        in.mi.dwFlags |= MOUSEEVENTF_MOVE;
        break;
    case RemoteInputType::LeftDown:
    case RemoteInputType::LeftUp:
    case RemoteInputType::RightDown:
    case RemoteInputType::RightUp:
    case RemoteInputType::MiddleDown:
    case RemoteInputType::MiddleUp: {
        const int code = ev.type - static_cast<int>(RemoteInputType::LeftDown);   // 0..5: down, up per button
        const int bit = 1 << (code / 2);
        const bool down = (code % 2) == 0;
        SessionLog::Write(std::string("remote button ") + (bit == 1 ? "left" : bit == 2 ? "right" : "middle") +
                          (down ? " down" : " up") + (GetSystemMetrics(SM_SWAPBUTTON) ? " (buttons swapped on this PC)" : ""));
        if (down) g_held.fetch_or(bit);
        else if (!(g_held.fetch_and(~bit) & bit)) return;   // a release without a press would open menus
        in.mi.dwFlags |= MOUSEEVENTF_MOVE | ButtonFlag(bit, down);
        break;
    }
    case RemoteInputType::MouseWheel:
        in.mi.dwFlags |= MOUSEEVENTF_WHEEL;
        in.mi.mouseData = static_cast<DWORD>(ev.delta);
        break;
    default:
        return;
    }

    SendInput(1, &in, sizeof(INPUT));
}
