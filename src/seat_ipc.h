#pragma once
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <cstdint>
#include <string>

namespace ipc {
constexpr DWORD magic = 0x31435348; // HSC1, wire protocol version 1
enum class Op : DWORD { register_agent = 1, assigned, ping, pong, rejected, stop, reconnect };
struct Message {
    DWORD version;
    Op op;
    DWORD value;
};
static_assert(sizeof(Message) == 12);

class Handle {
    HANDLE value_ = nullptr;
public:
    Handle() = default;
    Handle(const Handle&) = delete;
    Handle& operator=(const Handle&) = delete;
    ~Handle() { reset(); }
    void reset(HANDLE next = nullptr) {
        if (value_ && value_ != INVALID_HANDLE_VALUE) CloseHandle(value_);
        value_ = next;
    }
    HANDLE get() const { return value_; }
};

inline bool send(HANDLE pipe, Op op, DWORD value) {
    Message msg{magic, op, value};
    DWORD sent = 0;
    return WriteFile(pipe, &msg, sizeof(msg), &sent, nullptr) && sent == sizeof(msg);
}
}
