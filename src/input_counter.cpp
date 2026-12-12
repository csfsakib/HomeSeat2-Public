#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <hidusage.h>
#include "seat_bindings.h"

#include <algorithm>
#include <cstdint>
#include <iostream>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

namespace {

struct Source {
    HANDLE handle;
    DWORD type;
    std::uint64_t number;
    std::uint64_t packets;
    unsigned seat;
};

struct InputConsumer {
    std::uint64_t presses = 0, releases = 0, mouse_reports = 0;

    void accept(const RAWINPUT& packet) {
        if (packet.header.dwType == RIM_TYPEMOUSE) ++mouse_reports;
        else if (packet.data.keyboard.Flags & RI_KEY_BREAK) ++releases;
        else ++presses;
    }
};

struct Counts {
    std::array<InputConsumer, 2> consumers{};
    const SeatBindings* bindings = nullptr;
    std::vector<Source> sources;
    std::uint64_t next_number = 1;
    std::uint64_t unattributed = 0;
    std::uint64_t read_errors = 0;

    unsigned observe(const RAWINPUTHEADER& header,
                     decltype(&raw_devices::read_name) lookup = raw_devices::read_name) {
        if (header.dwType != RIM_TYPEMOUSE && header.dwType != RIM_TYPEKEYBOARD) {
            return 0;
        }
        if (!header.hDevice) {
            ++unattributed;
            return 0;
        }
        for (auto& source : sources) {
            if (source.handle == header.hDevice && source.type == header.dwType) {
                ++source.packets;
                return source.seat;
            }
        }
        unsigned seat = 0;
        if (bindings) {
            std::vector<wchar_t> path;
            if (lookup(header.hDevice, path) != ERROR_SUCCESS) {
                ++read_errors;
                return 0;
            }
            seat = bindings->seat_for(header.dwType, path.data());
        }
        sources.push_back({header.hDevice, header.dwType, next_number++, 1, seat});
        return seat;
    }

    void deliver(const RAWINPUT& packet,
                 decltype(&raw_devices::read_name) lookup = raw_devices::read_name) {
        const unsigned seat = observe(packet.header, lookup);
        if (seat != 0) consumers[seat - 1].accept(packet);
    }

    void remove(HANDLE handle) {
        sources.erase(std::remove_if(sources.begin(), sources.end(),
            [handle](const Source& source) { return source.handle == handle; }), sources.end());
    }
};

// One window and one message loop own all live counters in this process.
Counts counts;

std::wstring status_text() {
    std::wstring text = L"Focus this window and use a keyboard or mouse.\n\n";
    if (counts.sources.empty()) {
        text += L"Waiting for a device event...\n";
    }
    for (const auto& source : counts.sources) {
        if (counts.bindings)
            text += source.seat ? L"Seat " + std::to_wstring(source.seat) + L"  " : L"Unassigned  ";
        text += source.type == RIM_TYPEMOUSE ? L"Mouse #" : L"Keyboard #";
        text += std::to_wstring(source.number) + L"    " + std::to_wstring(source.packets) + L" packets\n";
    }
    text += L"\nUnattributed packets: " + std::to_wstring(counts.unattributed);
    text += L"\nInput read errors: " + std::to_wstring(counts.read_errors);
    if (counts.bindings) {
        for (unsigned i = 0; i < counts.consumers.size(); ++i) {
            const auto& c = counts.consumers[i];
            text += L"\nConsumer " + std::to_wstring(i+1) + L": presses " + std::to_wstring(c.presses)
                  + L", releases " + std::to_wstring(c.releases) + L", mouse " + std::to_wstring(c.mouse_reports);
        }
    }
    return text;
}

LRESULT CALLBACK window_proc(HWND window, UINT message, WPARAM wparam, LPARAM lparam) {
    switch (message) {
    case WM_INPUT: {
        if (GET_RAWINPUT_CODE_WPARAM(wparam) == RIM_INPUT) {
            RAWINPUT packet{};
            UINT size = sizeof(packet);
            const UINT bytes = GetRawInputData(reinterpret_cast<HRAWINPUT>(lparam), RID_INPUT,
                                                &packet, &size, sizeof(packet.header));
            const auto payload = packet.header.dwType == RIM_TYPEMOUSE ? sizeof(RAWMOUSE) : sizeof(RAWKEYBOARD);
            if (bytes != UINT(-1) && bytes >= offsetof(RAWINPUT,data) + payload &&
                bytes == packet.header.dwSize) {
                counts.deliver(packet);
            } else {
                ++counts.read_errors;
            }
            InvalidateRect(window, nullptr, FALSE);
        }
        break; // DefWindowProc releases foreground raw-input resources.
    }
    case WM_INPUT_DEVICE_CHANGE:
        if (wparam == GIDC_REMOVAL || wparam == GIDC_ARRIVAL) {
            counts.remove(reinterpret_cast<HANDLE>(lparam));
            InvalidateRect(window, nullptr, FALSE);
        }
        return 0;
    case WM_PAINT: {
        PAINTSTRUCT paint{};
        HDC dc = BeginPaint(window, &paint);
        FillRect(dc, &paint.rcPaint, GetSysColorBrush(COLOR_WINDOW));
        RECT area{};
        GetClientRect(window, &area);
        InflateRect(&area, -12, -12);
        SetTextColor(dc, GetSysColor(COLOR_WINDOWTEXT));
        SetBkMode(dc, TRANSPARENT);
        const auto text = status_text();
        DrawTextW(dc, text.c_str(), -1, &area, DT_LEFT | DT_NOPREFIX);
        EndPaint(window, &paint);
        return 0;
    }
    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    case WM_TIMER:
        DestroyWindow(window);
        return 0;
    }
    return DefWindowProcW(window, message, wparam, lparam);
}

bool simulated_counts_match() {
    Counts test;
    int tokens[4]{};
    auto packet = [&](int index, DWORD type) {
        test.observe({type, sizeof(RAWINPUTHEADER), &tokens[index], RIM_INPUT});
    };
    packet(0, RIM_TYPEKEYBOARD);
    packet(1, RIM_TYPEKEYBOARD);
    packet(2, RIM_TYPEMOUSE);
    packet(0, RIM_TYPEKEYBOARD);
    packet(3, RIM_TYPEMOUSE);
    packet(2, RIM_TYPEMOUSE);
    test.observe({RIM_TYPEMOUSE, sizeof(RAWINPUTHEADER), nullptr, RIM_INPUT});
    if (test.sources.size() != 4 || test.unattributed != 1) {
        return false;
    }
    for (unsigned int i = 0; i < 4; ++i) {
        const auto& source = test.sources[i];
        if (source.handle != &tokens[i] || source.packets != (i % 2 == 0 ? 2u : 1u)) {
            return false;
        }
    }
    test.remove(&tokens[0]);
    packet(0, RIM_TYPEKEYBOARD);
    return test.sources.size() == 4 && test.sources.back().number == 5 &&
           test.sources.back().packets == 1;
}

int win32_error(const char* operation, DWORD code) {
    std::cerr << operation << " failed (Win32 error " << code << ")\n";
    return 1;
}

bool consumer_isolation_test() {
    SeatBindings plan;
    std::istringstream config("HomeSeat2-v1\n\nk1\nm1\n\nk2\nm2\n");
    if (!plan.load_stream(config)) return false;
    Counts engine;
    engine.bindings = &plan;
    // Device identity can change when Windows reuses a removed handle.
    const wchar_t* paths[] = {L"k1", L"k2", L"m1", L"m2", L"unknown"};
    const auto lookup = [](HANDLE handle, std::vector<wchar_t>& out) -> DWORD {
        const auto path = *static_cast<const wchar_t**>(handle);
        out.assign(path, path + wcslen(path) + 1);
        return ERROR_SUCCESS;
    };
    auto deliver = [&](HANDLE handle, DWORD type, USHORT flags = 0) {
        RAWINPUT packet{};
        packet.header.hDevice = handle;
        packet.header.dwType = type;
        if (type == RIM_TYPEKEYBOARD) packet.data.keyboard.Flags = flags;
        engine.deliver(packet, lookup);
    };
    const auto& a = engine.consumers[0];
    const auto& b = engine.consumers[1];
    for (unsigned n = 1; n <= 100; ++n) {
        deliver(&paths[0], RIM_TYPEKEYBOARD);
        if (a.presses != n || b.presses != 0) return false;
        deliver(&paths[1], RIM_TYPEKEYBOARD, RI_KEY_BREAK);
        if (b.releases != n || a.releases != 0) return false;
        deliver(&paths[3], RIM_TYPEMOUSE);
        if (b.mouse_reports != n || a.mouse_reports != n-1) return false;
        deliver(&paths[2], RIM_TYPEMOUSE);
        if (a.mouse_reports != n || b.mouse_reports != n) return false;
    }
    deliver(nullptr, RIM_TYPEKEYBOARD);
    deliver(&paths[4], RIM_TYPEKEYBOARD);
    deliver(&paths[0], RIM_TYPEMOUSE);
    engine.remove(&paths[0]);
    paths[0] = L"k2";
    deliver(&paths[0], RIM_TYPEKEYBOARD);
    return a.presses == 100 && b.presses == 1 && a.mouse_reports == 100 && b.mouse_reports == 100;
}

} // namespace

int wmain(int argc, wchar_t* argv[]) {
    SeatBindings plan;
    const std::wstring_view mode = argc > 1 ? argv[1] : L"";
    const bool self_test = argc == 2 && mode == L"--self-test";
    const bool sample = mode == L"--sample";
    if (argc == 3 && (mode == L"--bindings" || mode == L"--check-bindings" || sample)) {
        if (!plan.load(argv[2])) {
            std::cerr << "Unreadable or invalid input plan (check format, duplicate or simulated input).\n";
            return 2;
        }
        counts.bindings = &plan;
        if (mode == L"--check-bindings") {
            std::vector<RAWINPUTDEVICELIST> devices;
            const DWORD error = raw_devices::read_devices(devices);
            if (error) return win32_error("GetRawInputDeviceList", error);
            for (const auto& item : devices) {
                if (item.dwType != RIM_TYPEKEYBOARD && item.dwType != RIM_TYPEMOUSE) continue;
                std::vector<wchar_t> path;
                const DWORD name_error = raw_devices::read_name(item.hDevice, path);
                if (name_error) return win32_error("GetRawInputDeviceInfoW", name_error);
                std::wcout << (item.dwType == RIM_TYPEKEYBOARD ? L"keyboard" : L"mouse")
                           << L" seat=" << plan.seat_for(item.dwType, path.data()) << L'\n';
            }
            return 0;
        }
    } else if (argc != 1 && !self_test) {
        std::cerr << "Usage: homeseat-input-counter [--self-test | --bindings FILE | --sample FILE | --check-bindings FILE]\n";
        return 2;
    }
    WNDCLASSW wc{};
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpfnWndProc = window_proc;
    wc.lpszClassName = L"HomeSeat2InputCounter";
    wc.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512));
    if (!RegisterClassW(&wc)) {
        return win32_error("RegisterClassW", GetLastError());
    }
    HWND window = CreateWindowExW(0, wc.lpszClassName, L"HomeSeat 2 - Input Counter",
        self_test ? 0 : WS_OVERLAPPEDWINDOW, CW_USEDEFAULT, CW_USEDEFAULT, 520, 360,
        self_test ? HWND_MESSAGE : nullptr, nullptr, wc.hInstance, nullptr);
    if (!window) {
        return win32_error("CreateWindowExW", GetLastError());
    }
    const RAWINPUTDEVICE devices[] = {
        {HID_USAGE_PAGE_GENERIC, HID_USAGE_GENERIC_KEYBOARD, RIDEV_DEVNOTIFY, window},
        {HID_USAGE_PAGE_GENERIC, HID_USAGE_GENERIC_MOUSE, RIDEV_DEVNOTIFY, window}
    };
    if (!RegisterRawInputDevices(devices, ARRAYSIZE(devices), sizeof(RAWINPUTDEVICE))) {
        const DWORD error = GetLastError();
        DestroyWindow(window);
        return win32_error("RegisterRawInputDevices", error);
    }
    if (self_test) {
        std::cout << "Guest Raw Input registration succeeded.\n";
        const bool passed = simulated_counts_match();
        std::cout << "Simulated source counting: " << (passed ? "PASS" : "FAIL") << '\n';
        DestroyWindow(window);
        const bool isolated = consumer_isolation_test();
        std::cout << "Interleaved seat delivery and handle reuse: " << (isolated ? "PASS" : "FAIL") << '\n';
        return passed && isolated ? 0 : 1;
    }
    ShowWindow(window, SW_SHOW);
    if (sample && !SetTimer(window, 1, 30000, nullptr)) return win32_error("SetTimer", GetLastError());
    MSG message{};
    BOOL result;
    while ((result = GetMessageW(&message, nullptr, 0, 0)) > 0) {
        TranslateMessage(&message);
        DispatchMessageW(&message);
    }
    if (result < 0) return win32_error("GetMessageW", GetLastError());
    if (counts.bindings) std::wcout << status_text() << L'\n';
    return 0;
}
