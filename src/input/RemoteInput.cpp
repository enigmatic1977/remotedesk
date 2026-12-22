#include "RemoteInput.h"
#include <atomic>

namespace {
std::atomic<ULONGLONG> g_lastInjectTick{ 0 };
}

ULONGLONG RemoteInput::LastInjectTick() {
    return g_lastInjectTick.load();
}

void RemoteInput::ReleaseAllModifiers() {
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
        in.mi.dwFlags |= MOUSEEVENTF_MOVE | MOUSEEVENTF_LEFTDOWN;
        break;
    case RemoteInputType::LeftUp:
        in.mi.dwFlags |= MOUSEEVENTF_MOVE | MOUSEEVENTF_LEFTUP;
        break;
    case RemoteInputType::RightDown:
        in.mi.dwFlags |= MOUSEEVENTF_MOVE | MOUSEEVENTF_RIGHTDOWN;
        break;
    case RemoteInputType::RightUp:
        in.mi.dwFlags |= MOUSEEVENTF_MOVE | MOUSEEVENTF_RIGHTUP;
        break;
    case RemoteInputType::MiddleDown:
        in.mi.dwFlags |= MOUSEEVENTF_MOVE | MOUSEEVENTF_MIDDLEDOWN;
        break;
    case RemoteInputType::MiddleUp:
        in.mi.dwFlags |= MOUSEEVENTF_MOVE | MOUSEEVENTF_MIDDLEUP;
        break;
    case RemoteInputType::MouseWheel:
        in.mi.dwFlags |= MOUSEEVENTF_WHEEL;
        in.mi.mouseData = static_cast<DWORD>(ev.delta);
        break;
    default:
        return;
    }

    SendInput(1, &in, sizeof(INPUT));
}
