#pragma once
#include "raw_devices.h"
#include <array>
#include <filesystem>
#include <fstream>
#include <string>

// Input slots only. Display selections are outside this component's scope.
class SeatBindings {
    std::array<std::wstring, 4> names_{};

    static bool same(const std::wstring& a, const std::wstring& b) {
        return CompareStringOrdinal(a.c_str(), -1, b.c_str(), -1, TRUE) == CSTR_EQUAL;
    }

public:
    bool load(const std::filesystem::path& path) {
        std::ifstream in(path);
        return load_stream(in);
    }

    bool load_stream(std::istream& in) {
        std::array<std::string, 7> rows;
        for (auto& row : rows)
            if (!std::getline(in, row) || row.size() > 32768 || row.find('\0') != row.npos)
                return false;
        if (rows[0].compare(0, 3, "\xef\xbb\xbf") == 0) rows[0].erase(0, 3);
        if (rows[0] != "HomeSeat2-v1" || in.peek() != EOF || in.bad()) return false;
        std::array<std::wstring, 4> next{};
        const int indices[] = {2, 3, 5, 6};
        for (int i = 0; i < 4; ++i) {
            const auto& row = rows[indices[i]];
            if (row.empty()) continue;
            if (row.compare(0, 5, "demo-") == 0) return false;
            const int bytes = static_cast<int>(row.size());
            next[i].resize(bytes);
            const int length = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS,
                row.data(), bytes, next[i].data(), bytes);
            if (!length) return false;
            next[i].resize(length);
            for (int j = 0; j < i; ++j)
                if (same(next[i], next[j])) return false;
        }
        names_ = std::move(next);
        return true;
    }

    unsigned seat_for(DWORD type, const wchar_t* path) const {
        if (!path || !*path || (type != RIM_TYPEKEYBOARD && type != RIM_TYPEMOUSE)) return 0;
        for (unsigned i = type == RIM_TYPEKEYBOARD ? 0 : 1; i < 4; i += 2)
            if (CompareStringOrdinal(names_[i].c_str(), -1, path, -1, TRUE) == CSTR_EQUAL)
                return i / 2 + 1;
        return 0;
    }
};
