#include "seat_ipc.h"
#include <iostream>

namespace {
constexpr int reconnect_requested = 10;

int run_connection(const wchar_t* endpoint, DWORD parent, const std::wstring& mode) {
    using namespace ipc;
    Handle pipe;
    // Only payload write permission. Generic write includes create-pipe-instance.
    const auto deadline = GetTickCount64() + 5000;
    for (;;) {
        pipe.reset(CreateFileW(endpoint, FILE_READ_DATA | FILE_WRITE_DATA | SYNCHRONIZE,
            0, nullptr, OPEN_EXISTING, SECURITY_SQOS_PRESENT | SECURITY_IDENTIFICATION, nullptr));
        if (pipe.get() != INVALID_HANDLE_VALUE || GetLastError() != ERROR_PIPE_BUSY ||
            GetTickCount64() >= deadline) break;
        Sleep(30);
    }
    if (pipe.get() == INVALID_HANDLE_VALUE) {
        std::cerr << "Open pipe failed: " << GetLastError() << '\n';
        return 3;
    }
    ULONG server = 0;
    DWORD session = 0;
    if (!GetNamedPipeServerProcessId(pipe.get(), &server) || server != parent ||
        !ProcessIdToSessionId(GetCurrentProcessId(), &session)) {
        std::cerr << "Pipe server/session verification failed: " << GetLastError() << '\n';
        return 4;
    }
    if (mode == L"wrong-session") session ^= 1;
    if (!send(pipe.get(), mode == L"bad-message" ? Op::ping : Op::register_agent, session)) return 5;
    bool registered = false;
    for (;;) {
        Message reply{};
        DWORD bytes = 0;
        if (!ReadFile(pipe.get(), &reply, sizeof(reply), &bytes, nullptr) ||
            bytes != sizeof(reply) || reply.version != magic) return 6;
        if (reply.op == Op::rejected) return 7;
        if (reply.op == Op::stop && registered) return 0;
        if (reply.op == Op::reconnect && registered) return reconnect_requested;
        if (!registered) {
            if (reply.op != Op::assigned || reply.value < 1 || reply.value > 2) return 8;
            registered = true;
            std::cout << "Agent " << GetCurrentProcessId() << " assigned seat " << reply.value << std::endl;
        } else if (reply.op != Op::pong) return 8;
        Sleep(150);
        if (!send(pipe.get(), Op::ping, 0)) return 9;
    }
}
}

int wmain(int argc, wchar_t** argv) {
    if (argc < 3 || argc > 4) return 2;
    wchar_t* end = nullptr;
    const DWORD parent = wcstoul(argv[2], &end, 10);
    if (!parent || *end) return 2;
    const std::wstring mode = argc == 4 ? argv[3] : L"";
    int result;
    do {
        result = run_connection(argv[1], parent, mode);
    } while (result == reconnect_requested);
    return result;
}
