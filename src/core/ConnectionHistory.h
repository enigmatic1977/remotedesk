#pragma once

#ifndef UNICODE
#define UNICODE
#endif
#include <windows.h>
#include <mutex>
#include <string>
#include <vector>

struct HistoryEntry {
    bool isOutgoing = true;
    bool autoAccept = false;
    bool customName = false;
    std::string rawId;
    std::wstring name;
    std::wstring lastTime;
};

class ConnectionHistory {
public:
    static bool Load();
    static bool Save();
    static void Record(bool isOutgoing, const std::string& rawId, const std::wstring& name);
    static void Rename(bool isOutgoing, const std::string& rawId, const std::wstring& newName);
    static void Remove(bool isOutgoing, const std::string& rawId);
    static void ToggleAutoAccept(const std::string& rawId);
    static bool IsAutoAccept(const std::string& rawId);
    static std::wstring DisplayName(bool isOutgoing, const std::string& rawId);
    static std::vector<HistoryEntry> Outgoing();
    static std::vector<HistoryEntry> Incoming();
    static std::wstring FormatId(const std::string& rawId);

private:
    static bool SaveLocked();
    static bool GetHistoryPath(wchar_t* outPath, size_t maxChars, bool ensureDir);
    static std::wstring CurrentTimeText();

    static inline std::mutex s_mutex;
    static inline std::vector<HistoryEntry> s_outgoing;
    static inline std::vector<HistoryEntry> s_incoming;
};
