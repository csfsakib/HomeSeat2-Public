#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <wtsapi32.h>

#include <iostream>
#include <vector>

namespace {
const wchar_t* state_name(WTS_CONNECTSTATE_CLASS state) {
    switch (state) {
    case WTSActive: return L"active";
    case WTSConnected: return L"connected";
    case WTSConnectQuery: return L"connecting";
    case WTSShadow: return L"shadow";
    case WTSDisconnected: return L"disconnected";
    case WTSIdle: return L"idle";
    case WTSListen: return L"listening";
    case WTSReset: return L"reset";
    case WTSDown: return L"down";
    case WTSInit: return L"initializing";
    default: return L"unknown";
    }
}

bool list_sessions() {
    DWORD process_session;
    if (!ProcessIdToSessionId(GetCurrentProcessId(), &process_session)) {
        std::wcerr << L"ProcessIdToSessionId error " << GetLastError() << L'\n';
        return false;
    }
    std::wcout << L"Process session: " << process_session << L'\n';
    const DWORD console = WTSGetActiveConsoleSessionId();
    if (console == MAXDWORD) std::wcout << L"Physical console: unattached\n";
    else std::wcout << L"Physical console session: " << console << L'\n';

    PWTS_SESSION_INFOW rows = nullptr;
    DWORD count = 0;
    if (!WTSEnumerateSessionsW(WTS_CURRENT_SERVER_HANDLE, 0, 1, &rows, &count)) {
        std::wcerr << L"WTSEnumerateSessionsW error " << GetLastError() << L'\n';
        return false;
    }
    std::wcout << L"Visible WTS sessions: " << count << L'\n';
    for (DWORD i = 0; i < count; ++i) {
        const auto& row = rows[i];
        std::wcout << row.SessionId << L"  " << state_name(row.State) << L"  "
                   << (row.pWinStationName ? row.pWinStationName : L"") << L'\n';
    }
    WTSFreeMemory(rows);
    return true;
}

LONG display_paths() {
    constexpr UINT32 flags = QDC_ONLY_ACTIVE_PATHS;
    for (int attempt = 0; attempt < 3; ++attempt) {
        UINT32 paths = 0, modes = 0;
        LONG result = GetDisplayConfigBufferSizes(flags, &paths, &modes);
        if (result != ERROR_SUCCESS) return result;
        // QueryDisplayConfig needs valid buffers even for an empty snapshot.
        std::vector<DISPLAYCONFIG_PATH_INFO> path_data(paths ? paths : 1);
        std::vector<DISPLAYCONFIG_MODE_INFO> mode_data(modes ? modes : 1);
        result = QueryDisplayConfig(flags, &paths, path_data.data(), &modes, mode_data.data(), nullptr);
        if (result == ERROR_INSUFFICIENT_BUFFER) continue;
        if (result != ERROR_SUCCESS) return result;
        std::wcout << L"Active display paths visible to caller: " << paths << L'\n';
        for (UINT32 i = 0; i < paths; ++i) {
            const auto& source = path_data[i].sourceInfo;
            const auto& target = path_data[i].targetInfo;
            std::wcout << L"Source (adapter " << source.adapterId.HighPart << L":" << source.adapterId.LowPart
                       << L", id " << source.id << L") -> target (adapter " << target.adapterId.HighPart
                       << L":" << target.adapterId.LowPart << L", id " << target.id << L")\n";
        }
        return ERROR_SUCCESS;
    }
    return ERROR_INSUFFICIENT_BUFFER;
}
}

int main() {
    const bool sessions_ok = list_sessions();
    const LONG display_error = display_paths();
    if (display_error != ERROR_SUCCESS)
        std::wcerr << L"Display path query unavailable (Win32 error " << display_error << L")\n";
    if (!sessions_ok) return 1;
    return display_error == ERROR_SUCCESS ? 0 : 2;
}
