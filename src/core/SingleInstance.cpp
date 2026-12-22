#include "SingleInstance.h"

SingleInstance::SingleInstance(const wchar_t* mutexName, const wchar_t* windowClassName)
    : m_mutexName(mutexName), m_windowClassName(windowClassName) {}

SingleInstance::~SingleInstance() {
    if (m_mutex) {
        CloseHandle(m_mutex);
        m_mutex = nullptr;
    }
}

bool SingleInstance::TryAcquire() {
    m_mutex = CreateMutexW(nullptr, TRUE, m_mutexName);
    if (m_mutex && GetLastError() == ERROR_ALREADY_EXISTS) {
        HWND existing = FindWindowW(m_windowClassName, nullptr);
        if (!existing) {
            // Previous instance may still be shutting down; wait briefly
            for (int i = 0; i < 8 && !existing; ++i) {
                Sleep(50);
                existing = FindWindowW(m_windowClassName, nullptr);
            }
        }
        if (existing) {
            if (IsIconic(existing)) {
                ShowWindow(existing, SW_RESTORE);
            }
            SetForegroundWindow(existing);
            CloseHandle(m_mutex);
            m_mutex = nullptr;
            return false;
        }
        // No window exists for the old mutex holder (stuck/zombie shutdown); allow launch
        return true;
    }
    return m_mutex != nullptr;
}
