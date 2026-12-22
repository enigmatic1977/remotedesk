#!/bin/sh
set -e
cd "$(dirname "$0")"
mkdir -p 'bin$'

windres src/usb/UsbDrivers.rc -O coff -o src/usb/UsbDrivers.o

g++ -std=c++17 -O2 -m64 -static -static-libgcc -static-libstdc++ -municode -mwindows \
    src/main.cpp src/core/*.cpp src/ui/*.cpp src/views/*.cpp src/app/*.cpp src/net/*.cpp src/media/*.cpp src/input/*.cpp src/usb/*.cpp src/usb/UsbDrivers.o \
    -o 'bin$/RemoteDesk.exe' -lgdi32 -luser32 -lcrypt32 -lshell32 -lws2_32 -lsecur32 -lgdiplus -lole32 -luuid -lcomctl32 -lwinmm -lmfuuid -lsetupapi
echo "OK (x64) -> bin\$/RemoteDesk.exe"

if command -v i686-w64-mingw32-g++ >/dev/null 2>&1; then
    i686-w64-mingw32-g++ -std=c++17 -O2 -static -static-libgcc -static-libstdc++ -municode -mwindows \
        src/main.cpp src/core/*.cpp src/ui/*.cpp src/views/*.cpp src/app/*.cpp src/net/*.cpp src/media/*.cpp src/input/*.cpp src/usb/*.cpp \
        -o 'bin$/RemoteDesk_x86.exe' -lgdi32 -luser32 -lcrypt32 -lshell32 -lws2_32 -lsecur32 -lgdiplus -lole32 -luuid -lcomctl32 -lwinmm -lmfuuid -lsetupapi
    echo "OK (x86) -> bin\$/RemoteDesk_x86.exe"
fi
