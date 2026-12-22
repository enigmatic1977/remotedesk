#pragma once

#ifndef UNICODE
#define UNICODE
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <cstdint>

enum class RemoteInputType : uint8_t {
    MouseMove = 1,
    LeftDown = 2,
    LeftUp = 3,
    RightDown = 4,
    RightUp = 5,
    MiddleDown = 6,
    MiddleUp = 7,
    MouseWheel = 8,
    KeyDown = 9,
    KeyUp = 10
};

#pragma pack(push, 1)
struct RemoteInputEvent {
    uint8_t type = 0;
    uint16_t x = 0;     // normalized 0..65535
    uint16_t y = 0;     // normalized 0..65535
    int16_t delta = 0;  // wheel delta
    uint16_t vk = 0;    // virtual key code
};
#pragma pack(pop)

class RemoteInput {
public:
    static void Inject(const RemoteInputEvent& ev);
    static void ReleaseAllModifiers();
    static ULONGLONG LastInjectTick();
};
