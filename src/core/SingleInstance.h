#pragma once

#ifndef UNICODE
#define UNICODE
#endif
#include <windows.h>

class SingleInstance {
public:
    SingleInstance(const wchar_t* mutexName, const wchar_t* windowClassName);
    ~SingleInstance();

    SingleInstance(const SingleInstance&) = delete;
    SingleInstance& operator=(const SingleInstance&) = delete;

    bool TryAcquire();

private:
    const wchar_t* m_mutexName;
    const wchar_t* m_windowClassName;
    HANDLE m_mutex = nullptr;
};
