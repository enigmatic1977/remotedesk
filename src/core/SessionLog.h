#pragma once
#include <string>

// One log file per peer and day: %TEMP%\RemoteDesk\<peerId>_<peerName>_<date>.log
namespace SessionLog {
void SetPeer(const std::string& peerId, const std::wstring& peerName, const char* role);
void Write(const std::string& line);        // adds a time stamp
void WriteStamped(const std::string& line); // line already carries one (USB trace)
}
