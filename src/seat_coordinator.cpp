#include "seat_ipc.h"
#include <sddl.h>
#include <objbase.h>
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <vector>

using namespace ipc;
namespace {
void require(bool condition, const char* what) {
    if (!condition) throw std::runtime_error(what);
}

struct PipeSecurity {
    PSECURITY_DESCRIPTOR descriptor = nullptr;
    SECURITY_ATTRIBUTES attributes{sizeof(SECURITY_ATTRIBUTES), nullptr, FALSE};
    explicit PipeSecurity(const std::wstring& allowed_user = L"") {
        HANDLE raw = nullptr;
        require(OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &raw), "OpenProcessToken");
        Handle token;
        token.reset(raw);
        DWORD size = 0;
        GetTokenInformation(raw, TokenGroups, nullptr, 0, &size);
        std::vector<BYTE> buffer(size);
        require(GetTokenInformation(raw, TokenGroups, buffer.data(), size, &size), "TokenGroups");
        const auto groups = reinterpret_cast<TOKEN_GROUPS*>(buffer.data());
        for (DWORD i = 0; i < groups->GroupCount; ++i) {
            const auto& group = groups->Groups[i];
            if ((group.Attributes & SE_GROUP_LOGON_ID) != SE_GROUP_LOGON_ID) continue;
            PWSTR sid = nullptr;
            require(ConvertSidToStringSidW(group.Sid, &sid), "ConvertSidToStringSidW");
            // Generic read plus FILE_WRITE_DATA, excluding FILE_CREATE_PIPE_INSTANCE.
            std::wstring acl = L"D:P(A;;0x0012008b;;;" + std::wstring(sid) + L")";
            if (!allowed_user.empty()) acl += L"(A;;0x0012008b;;;" + allowed_user + L")";
            LocalFree(sid);
            require(ConvertStringSecurityDescriptorToSecurityDescriptorW(acl.c_str(),
                SDDL_REVISION_1, &descriptor, nullptr), "pipe DACL");
            attributes.lpSecurityDescriptor = descriptor;
            return;
        }
        throw std::runtime_error("No interactive logon SID");
    }
    ~PipeSecurity() { LocalFree(descriptor); }
};

std::wstring test_user_sid() {
    wchar_t machine[MAX_COMPUTERNAME_LENGTH + 1]{};
    DWORD length = MAX_COMPUTERNAME_LENGTH + 1;
    wchar_t permitted_machine[MAX_COMPUTERNAME_LENGTH + 1]{};
    wchar_t test_user[257]{};
    const DWORD host_size = GetEnvironmentVariableW(L"HOMESEAT_TEST_MACHINE", permitted_machine,
                                                     MAX_COMPUTERNAME_LENGTH + 1);
    const DWORD user_size = GetEnvironmentVariableW(L"HOMESEAT_TEST_USER", test_user, 257);
    require(host_size && host_size <= MAX_COMPUTERNAME_LENGTH &&
            GetComputerNameW(machine, &length) && _wcsicmp(machine, permitted_machine) == 0,
            "cross-session experiment requires the configured test machine");
    require(user_size && user_size < 257 && std::wstring(test_user).find_first_of(L"\\/@") == std::wstring::npos,
            "configure a local test account name");
    const auto account = std::wstring(machine) + L"\\" + test_user;
    BYTE sid[SECURITY_MAX_SID_SIZE]{};
    wchar_t domain[256]{};
    DWORD bytes = sizeof(sid), chars = 256;
    SID_NAME_USE use{};
    require(LookupAccountNameW(nullptr, account.c_str(), sid, &bytes, domain, &chars, &use)
            && use == SidTypeUser, "local test user missing");
    PWSTR text = nullptr;
    require(ConvertSidToStringSidW(sid, &text), "account SID");
    std::wstring result(text);
    LocalFree(text);
    return result;
}

bool matches_pipe_user(HANDLE pipe, const std::wstring& expected) {
    if (!ImpersonateNamedPipeClient(pipe)) return false;
    HANDLE raw = nullptr;
    BOOL opened = OpenThreadToken(GetCurrentThread(), TOKEN_QUERY, TRUE, &raw);
    if (!RevertToSelf()) std::terminate();
    if (!opened) return false;
    Handle token;
    token.reset(raw);
    DWORD bytes = 0;
    GetTokenInformation(raw, TokenUser, nullptr, 0, &bytes);
    std::vector<BYTE> data(bytes);
    if (!GetTokenInformation(raw, TokenUser, data.data(), bytes, &bytes)) return false;
    PWSTR text = nullptr;
    if (!ConvertSidToStringSidW(reinterpret_cast<TOKEN_USER*>(data.data())->User.Sid, &text)) return false;
    bool matches = expected == text;
    LocalFree(text);
    return matches;
}

struct Seat {
    DWORD number;
    std::wstring endpoint;
    Handle pipe, agent;
    bool connected = false, registered = false;
    std::wstring external_user;
    ULONG verified_session = 0, peer_pid = 0;
    ULONGLONG deadline = 0;
    unsigned denied_pid = 0, denied_session = 0, denied_message = 0, pings = 0, registrations = 0;
    Seat(DWORD n, const std::wstring& prefix, SECURITY_ATTRIBUTES& security)
        : number(n), endpoint(prefix + std::to_wstring(n)) {
        pipe.reset(CreateNamedPipeW(endpoint.c_str(), PIPE_ACCESS_DUPLEX | FILE_FLAG_FIRST_PIPE_INSTANCE,
            PIPE_TYPE_MESSAGE | PIPE_READMODE_MESSAGE | PIPE_NOWAIT | PIPE_REJECT_REMOTE_CLIENTS,
            1, 1024, 1024, 0, &security));
        require(pipe.get() != INVALID_HANDLE_VALUE, "CreateNamedPipeW");
    }
    void disconnect() {
        DisconnectNamedPipe(pipe.get());
        connected = registered = false;
    }
    void poll(DWORD own_session) {
        if (!connected) {
            BOOL ok = ConnectNamedPipe(pipe.get(), nullptr);
            DWORD err = ok ? ERROR_SUCCESS : GetLastError();
            // In nonblocking mode success marks a fresh instance listening.
            if (ok) return;
            if (err == ERROR_PIPE_LISTENING) return;
            if (err == ERROR_NO_DATA) { disconnect(); return; }
            require(err == ERROR_PIPE_CONNECTED, "ConnectNamedPipe");
            ULONG pid = 0;
            if (!GetNamedPipeClientProcessId(pipe.get(), &pid) ||
                (external_user.empty() && (!agent.get() || WaitForSingleObject(agent.get(), 0) != WAIT_TIMEOUT ||
                 pid != GetProcessId(agent.get())))) {
                ++denied_pid;
                disconnect();
                return;
            }
            connected = true;
            peer_pid = pid;
            deadline = GetTickCount64() + 5000;
        }
        Message msg{};
        DWORD bytes = 0;
        if (!ReadFile(pipe.get(), &msg, sizeof(msg), &bytes, nullptr)) {
            DWORD error = GetLastError();
            if (error == ERROR_NO_DATA && GetTickCount64() < deadline) return;
            disconnect();
            return;
        }
        if (bytes != sizeof(msg) || msg.version != magic ||
            msg.op != (registered ? Op::ping : Op::register_agent)) {
            ++denied_message;
            send(pipe.get(), Op::rejected, 0);
            disconnect();
            return;
        }
        if (!registered) {
            ULONG actual = 0;
            if (!GetNamedPipeClientSessionId(pipe.get(), &actual) || actual != msg.value ||
                (external_user.empty() ? actual != own_session :
                 (actual == own_session || actual != WTSGetActiveConsoleSessionId() ||
                  !matches_pipe_user(pipe.get(), external_user)))) {
                ++denied_session;
                send(pipe.get(), Op::rejected, 0);
                disconnect();
                return;
            }
            registered = send(pipe.get(), Op::assigned, number);
            if (!registered) { disconnect(); return; }
            ++registrations;
            verified_session = actual;
        } else {
            if (!send(pipe.get(), Op::pong, number)) { disconnect(); return; }
            ++pings;
        }
        deadline = GetTickCount64() + 5000;
    }
};

void launch(Handle& process, const std::wstring& exe, const Seat& seat, const wchar_t* test_mode = L"") {
    std::wstring cmd = L"\"" + exe + L"\" \"" + seat.endpoint + L"\" " +
        std::to_wstring(GetCurrentProcessId()) + L" " + test_mode;
    STARTUPINFOW startup{ };
    startup.cb = sizeof(startup);
    PROCESS_INFORMATION child{};
    require(CreateProcessW(exe.c_str(), cmd.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr,
                           &startup, &child), "CreateProcessW agent");
    CloseHandle(child.hThread);
    process.reset(child.hProcess);
}

volatile LONG stopping = 0;
BOOL WINAPI on_interrupt(DWORD event) {
    if (event != CTRL_C_EVENT && event != CTRL_BREAK_EVENT) return FALSE;
    InterlockedExchange(&stopping, 1);
    return TRUE;
}
}

int wmain(int argc, wchar_t** argv) {
    try {
        const bool test = argc == 2 && std::wstring(argv[1]) == L"--self-test";
        const bool cross = argc == 2 && std::wstring(argv[1]) == L"--cross-session";
        if (argc != 1 && !test && !cross) return 2;
        DWORD session;
        require(ProcessIdToSessionId(GetCurrentProcessId(), &session), "ProcessIdToSessionId");
        GUID id{};
        require(SUCCEEDED(CoCreateGuid(&id)), "CoCreateGuid");
        wchar_t guid[40]{};
        StringFromGUID2(id, guid, 40);
        std::wstring prefix = L"\\\\.\\pipe\\HomeSeat2-" + std::wstring(guid) + L"-";
        wchar_t path[32768]{};
        require(GetModuleFileNameW(nullptr, path, 32768) > 0, "GetModuleFileNameW");
        const auto exe = (std::filesystem::path(path).parent_path() / L"homeseat-agent.exe").wstring();
        PipeSecurity security;
        const auto external_user = cross ? test_user_sid() : L"";
        PipeSecurity second_security(external_user);
        Seat first(1, prefix, security.attributes), second(2, prefix, second_security.attributes);
        second.external_user = external_user;
        auto poll = [&] { first.poll(session); second.poll(session); Sleep(10); };
        auto until = [&](auto done, const char* what) {
            const auto deadline = GetTickCount64() + 10000;
            while (!done()) { require(GetTickCount64() < deadline, what); poll(); }
        };
        if (cross) {
            launch(first.agent, exe, first);
            until([&]{ return first.pings > 0; }, "agent A unavailable");
            std::wcout << L"JOIN: \"" << exe << L"\" " << second.endpoint
                       << L" " << GetCurrentProcessId() << std::endl;
            while (!second.registered) { poll(); require(first.registered, "agent A disconnected"); }
            auto a = first.pings, b = second.pings;
            const auto end = GetTickCount64() + 10000;
            while (GetTickCount64() < end) {
                poll();
                require(first.registered && second.registered, "lost connection during overlap");
            }
            require(first.pings-a >= 2 && second.pings-b >= 2, "insufficient overlapping heartbeats");
            std::cout << "OVERLAP VERIFIED: A session " << first.verified_session << " PID " << first.peer_pid
                      << " heartbeats " << first.pings-a << "; B session " << second.verified_session
                      << " PID " << second.peer_pid << " heartbeats " << second.pings-b << std::endl;
        } else if (test) {
            launch(second.agent, exe, second);
            until([&]{ return second.pings > 0; }, "seat 2 registration");
            Handle outsider;
            launch(outsider, exe, first);
            // Occupy the endpoint with a real unauthorised client, then pin
            // a different live process as the intended first-seat agent.
            const auto attempt_deadline = GetTickCount64() + 10000;
            DWORD available = 0;
            while (!PeekNamedPipe(first.pipe.get(), nullptr, 0, nullptr, &available, nullptr) ||
                   available < sizeof(Message)) {
                require(GetTickCount64() < attempt_deadline, "outsider connection");
                second.poll(session);
                Sleep(10);
            }
            launch(first.agent, exe, first, L"wrong-session");
            until([&]{ return first.denied_pid == 1 && WaitForSingleObject(outsider.get(),0)==WAIT_OBJECT_0; },
                  "unauthorized PID rejection");
            until([&]{ return first.denied_session == 1 && WaitForSingleObject(first.agent.get(),0)==WAIT_OBJECT_0; },
                  "session mismatch rejection");
            launch(first.agent, exe, first, L"bad-message");
            until([&]{ return first.denied_message == 1 && WaitForSingleObject(first.agent.get(),0)==WAIT_OBJECT_0; },
                  "protocol rejection");
            launch(first.agent, exe, first);
            until([&]{ return first.pings > 0 && second.registered; }, "simultaneous registration");
            DWORD original = GetProcessId(first.agent.get());
            require(send(first.pipe.get(), Op::reconnect, 0), "request agent reconnect");
            until([&]{ return first.registrations == 2 && first.registered; }, "same agent reconnect");
            require(send(first.pipe.get(), Op::stop, 0), "agent stop");
            until([&]{ return !first.connected && WaitForSingleObject(first.agent.get(),0)==WAIT_OBJECT_0; },
                  "disconnect detection");
            auto pings1 = first.pings, pings2 = second.pings;
            launch(first.agent, exe, first);
            until([&]{ return first.pings > pings1 && second.pings > pings2; }, "re-registration");
            std::cout << "PASS: PID rejection, session mismatch, malformed registration, two active seats, "
                      << "same-PID reconnect, disconnect and replacement. Session " << session << ", seat 1 PIDs " << original
                      << " -> " << GetProcessId(first.agent.get()) << ", seat 2 PID " << GetProcessId(second.agent.get()) << '\n';
        } else {
            require(SetConsoleCtrlHandler(on_interrupt, TRUE), "SetConsoleCtrlHandler");
            launch(first.agent, exe, first);
            launch(second.agent, exe, second);
            std::cout << "Coordinator ready. Ctrl+C to stop.\n";
            while (!InterlockedCompareExchange(&stopping, 0, 0)) {
                poll();
                for (Seat* seat : {&first, &second}) {
                    if (WaitForSingleObject(seat->agent.get(),0) == WAIT_OBJECT_0) {
                        seat->disconnect();
                        DWORD code = 0;
                        require(GetExitCodeProcess(seat->agent.get(), &code), "agent exit status");
                        // Surface startup/authentication failures instead of a respawn loop.
                        require(code == 0 || seat->registrations != 0, "agent failed before registration");
                        seat->registrations = 0;
                        launch(seat->agent, exe, *seat);
                    }
                }
            }
        }
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
