#pragma once
#include <windows.h>
#include <vector>

namespace raw_devices {
inline DWORD read_devices(std::vector<RAWINPUTDEVICELIST>& devices) {
    for (int attempt = 0; attempt < 3; ++attempt) {
        UINT count = 0;
        if (GetRawInputDeviceList(nullptr, &count, sizeof(RAWINPUTDEVICELIST)) == UINT(-1)) {
            return GetLastError();
        }
        devices.resize(count);
        if (count == 0) {
            return ERROR_SUCCESS;
        }

        const UINT copied = GetRawInputDeviceList(devices.data(), &count, sizeof(RAWINPUTDEVICELIST));
        if (copied != UINT(-1)) {
            devices.resize(copied);
            return ERROR_SUCCESS;
        }
        const DWORD error = GetLastError();
        if (error != ERROR_INSUFFICIENT_BUFFER) {
            return error;
        }
    }
    return ERROR_INSUFFICIENT_BUFFER;
}

inline DWORD read_name(HANDLE device, std::vector<wchar_t>& name) {
    UINT characters = 0;
    if (GetRawInputDeviceInfoW(device, RIDI_DEVICENAME, nullptr, &characters) == UINT(-1)) {
        return GetLastError();
    }
    if (characters == 0) {
        return ERROR_INVALID_DATA;
    }
    // RIDI_DEVICENAME uses character counts. Keep one extra terminator.
    name.assign(static_cast<size_t>(characters) + 1, L'\0');
    if (GetRawInputDeviceInfoW(device, RIDI_DEVICENAME, name.data(), &characters) == UINT(-1)) {
        return GetLastError();
    }
    return name.front() == L'\0' ? ERROR_INVALID_DATA : ERROR_SUCCESS;
}

}
