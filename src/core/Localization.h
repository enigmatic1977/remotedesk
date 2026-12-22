#pragma once

#ifndef UNICODE
#define UNICODE
#endif
#include <windows.h>

enum class Lang {
    En = 0,
    Tr = 1
};

struct AppStrings {
    const wchar_t* tabs[4];
    const wchar_t* myId;
    const wchar_t* copyId;
    const wchar_t* copied;
    const wchar_t* remoteId;
    const wchar_t* connect;
    const wchar_t* settingsTitle;
    const wchar_t* languageLabel;
    const wchar_t* langEnglish;
    const wchar_t* langTurkish;
    const wchar_t* themeLabel;
    const wchar_t* themeDark;
    const wchar_t* themeLight;
    const wchar_t* themeGray;
    const wchar_t* statusOnline;
    const wchar_t* statusConnecting;
    const wchar_t* statusOffline;
    const wchar_t* sessionConnectingP2P;
    const wchar_t* sessionConnectedP2P;
    const wchar_t* sessionConnectingRelay;
    const wchar_t* sessionConnectedRelay;
    const wchar_t* sessionOffline;
    const wchar_t* sessionWaitingApproval;
    const wchar_t* sessionRejected;
    const wchar_t* sessionReconnecting;
    const wchar_t* sessionPeerReconnecting;
    const wchar_t* sessionPeerClosed;
    const wchar_t* disconnect;
    const wchar_t* confirmDisconnectTitle;
    const wchar_t* confirmDisconnectMsg;
    const wchar_t* incomingReqTitle;
    const wchar_t* incomingReqMsg;
    const wchar_t* toastConnectedTitle;
    const wchar_t* toastDisconnectedTitle;
    const wchar_t* toastReconnectingTitle;
    const wchar_t* toastReconnectingMsg;
    const wchar_t* toastHostConnectedMsg;
    const wchar_t* toastCancelledMsg;
    const wchar_t* btnYes;
    const wchar_t* btnNo;
    const wchar_t* hostConnectedBanner;
    const wchar_t* btnFullscreen;
    const wchar_t* btnExitFullscreen;
    const wchar_t* qualityPrefix;
    const wchar_t* qualityLabels[4];
    const wchar_t* chatTitle;
    const wchar_t* usbTabTitle;
    const wchar_t* btnSend;
    const wchar_t* chatSelfLabel;
    const wchar_t* chatPeerLabel;
    const wchar_t* btnPanel;
    const wchar_t* btnPrivacy;
    const wchar_t* privacyTitle;
    const wchar_t* privacyMsg;
    const wchar_t* fileReadyTitle;
    const wchar_t* fileReadyMsg;
    const wchar_t* fileRelayLimitTitle;
    const wchar_t* fileRelayLimitMsg;
    const wchar_t* fileSendingPrefix;
    const wchar_t* fileReceivingPrefix;
    const wchar_t* historyOutgoingTitle;
    const wchar_t* historyIncomingTitle;
    const wchar_t* historyEmpty;
    const wchar_t* confirmRemoveHistoryTitle;
    const wchar_t* confirmRemoveHistoryMsg;
    const wchar_t* tipConnect;
    const wchar_t* tipRemove;
    const wchar_t* tipAutoAcceptOn;
    const wchar_t* tipAutoAcceptOff;
    const wchar_t* tipRename;
    const wchar_t* newsTitle;
    const wchar_t* changelogTitle;
    const wchar_t* sysInfoTitle;
    const wchar_t* tipsTitle;
    const wchar_t* btnAudio;
    const wchar_t* btnRecord;
    const wchar_t* btnStopRecord;
    const wchar_t* recordPathLabel;
    const wchar_t* btnBrowse;
    const wchar_t* toastRecordSavedTitle;
    const wchar_t* toastRecordSavedMsg;
    const wchar_t* usbEmpty;
    const wchar_t* usbExternalTag;
    const wchar_t* usbAttachBtn;
    const wchar_t* usbDetachBtn;
    const wchar_t* usbDriverMissingTitle;
    const wchar_t* usbDriverMissingMsg;
    const wchar_t* usbFilterNewOnly;
    const wchar_t* usbAutoConnectNew;
    const wchar_t* usbEmptyNew;
    const wchar_t* usbAttachedTitle;
    const wchar_t* usbAttachedMsg;
    const wchar_t* usbFailedTitle;
    const wchar_t* usbHostDriverMissingMsg;
    const wchar_t* usbHostCaptureFailedMsg;
    const wchar_t* usbLocalFailedMsg;
    const wchar_t* usbTimeoutMsg;
    const wchar_t* usbGenericFailedMsg;
    const wchar_t* usbLostTitle;
    const wchar_t* usbLostMsg;
};

class Localization {
public:
    static void DetectSystemLanguage();
    static void SetLanguage(Lang lang);
    static Lang CurrentLanguage();
    static const AppStrings& Strings();

private:
    static inline Lang s_lang = Lang::En;
};


