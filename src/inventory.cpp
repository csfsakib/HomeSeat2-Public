#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "raw_devices.h"

#include <iostream>
#include <string_view>
#include <vector>

namespace {

const wchar_t* device_type(DWORD type) {
    switch (type) {
    case RIM_TYPEKEYBOARD: return L"keyboard";
    case RIM_TYPEMOUSE: return L"mouse";
    case RIM_TYPEHID: return L"HID";
    default: return L"unknown";
    }
}

struct MonitorList {
    unsigned int count = 0;
    bool complete = true;
};

BOOL CALLBACK print_monitor(HMONITOR monitor, HDC, LPRECT, LPARAM context) {
    auto& list = *reinterpret_cast<MonitorList*>(context);
    ++list.count;
    MONITORINFOEXW info{};
    info.cbSize = sizeof(info);
    if (!GetMonitorInfoW(monitor, &info)) {
        std::wcerr << L"Could not read monitor " << list.count << L'\n';
        list.complete = false;
        return TRUE;
    }
    const RECT& bounds = info.rcMonitor;
    std::wcout << info.szDevice << L"  desktop bounds (" << bounds.left << L", " << bounds.top
               << L") to (" << bounds.right << L", " << bounds.bottom << L")"
               << ((info.dwFlags & MONITORINFOF_PRIMARY) ? L"  primary" : L"") << L'\n';
    return TRUE;
}

int list_monitors() {
    MonitorList list;
    if (!EnumDisplayMonitors(nullptr, nullptr, print_monitor, reinterpret_cast<LPARAM>(&list))) {
        std::wcerr << L"Monitor enumeration failed\n";
        return 1;
    }
    std::wcout << L"Desktop monitors enumerated: " << list.count << L'\n';
    return list.complete ? 0 : 2;
}

} // namespace

int main(int argc, char* argv[]) {
    if (argc == 2 && std::string_view(argv[1]) == "--displays") {
        return list_monitors();
    }
    if (argc != 1) {
        std::wcerr << L"Usage: homeseat-inventory [--displays]\n";
        return 1;
    }
    std::vector<RAWINPUTDEVICELIST> devices;
    const DWORD list_error = raw_devices::read_devices(devices);
    if (list_error != ERROR_SUCCESS) {
        std::wcerr << L"Device list failed (Win32 error " << list_error << L")\n";
        return 1;
    }

    std::wcout << L"Raw Input entries visible in this session: " << devices.size() << L'\n';
    bool complete = true;
    std::vector<wchar_t> name;
    for (const auto& device : devices) {
        std::wcout << device_type(device.dwType) << L"\t";
        const DWORD name_error = raw_devices::read_name(device.hDevice, name);
        if (name_error == ERROR_SUCCESS) {
            std::wcout << name.data() << L'\n';
        } else {
            std::wcout << L"<name unavailable, Win32 error " << name_error << L">\n";
            complete = false;
        }
    }
    return complete ? 0 : 2;
}
