#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <psapi.h>

#include <cstdint>
#include <cstring>
#include <string>
#include <type_traits>
#include <vector>

namespace Mem {

inline uintptr_t GetModuleBase(const wchar_t* module_name) {
    HMODULE mod = GetModuleHandleW(module_name);
    return reinterpret_cast<uintptr_t>(mod);
}

inline bool IsReadableRange(uintptr_t addr, size_t size) {
    if (addr == 0 || size == 0) return false;
    if (addr + size < addr) return false; // overflow

    MEMORY_BASIC_INFORMATION mbi{};
    uintptr_t current = addr;
    const uintptr_t end = addr + size;

    while (current < end) {
        if (VirtualQuery(reinterpret_cast<LPCVOID>(current), &mbi, sizeof(mbi)) == 0) {
            return false;
        }
        if (mbi.State != MEM_COMMIT) return false;
        if (mbi.Protect & (PAGE_NOACCESS | PAGE_GUARD)) return false;

        const uintptr_t region_end =
            reinterpret_cast<uintptr_t>(mbi.BaseAddress) + mbi.RegionSize;
        if (region_end <= current) return false;
        current = region_end;
    }
    return true;
}

template <typename T>
inline bool SafeRead(uintptr_t addr, T& out) {
    static_assert(std::is_trivially_copyable_v<T>, "SafeRead exige tipo trivial");
    if (!IsReadableRange(addr, sizeof(T))) return false;
    std::memcpy(&out, reinterpret_cast<const void*>(addr), sizeof(T));
    return true;
}

inline bool SafeReadBytes(uintptr_t addr, void* dst, size_t size) {
    if (!dst || !IsReadableRange(addr, size)) return false;
    std::memcpy(dst, reinterpret_cast<const void*>(addr), size);
    return true;
}

inline uintptr_t ResolveRipRelative(uintptr_t instr_addr, int disp_offset, size_t instr_len) {
    int32_t disp = 0;
    if (!SafeRead<int32_t>(instr_addr + static_cast<uintptr_t>(disp_offset), disp)) {
        return 0;
    }
    return instr_addr + instr_len + static_cast<uintptr_t>(static_cast<int64_t>(disp));
}

struct PatternByte {
    uint8_t value = 0;
    bool wildcard = false;
};

inline std::vector<PatternByte> ParsePattern(const char* ida_pattern) {
    std::vector<PatternByte> bytes;
    if (!ida_pattern) return bytes;

    const char* p = ida_pattern;
    while (*p) {
        while (*p == ' ' || *p == '\t') ++p;
        if (!*p) break;

        if (*p == '?') {
            bytes.push_back({0, true});
            ++p;
            if (*p == '?') ++p;
        } else {
            char hex[3] = {0, 0, 0};
            hex[0] = *p++;
            if (*p && *p != ' ' && *p != '\t') hex[1] = *p++;
            char* end_ptr = nullptr;
            unsigned long v = std::strtoul(hex, &end_ptr, 16);
            bytes.push_back({static_cast<uint8_t>(v & 0xFF), false});
        }
    }
    return bytes;
}

inline uintptr_t PatternScan(const wchar_t* module_name, const char* ida_pattern) {
    const uintptr_t base = GetModuleBase(module_name);
    if (base == 0) return 0;

    const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
    if (dos->e_magic != IMAGE_DOS_SIGNATURE) return 0;

    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(
        base + static_cast<uintptr_t>(dos->e_lfanew));
    if (nt->Signature != IMAGE_NT_SIGNATURE) return 0;

    const size_t image_size = nt->OptionalHeader.SizeOfImage;
    const auto pattern = ParsePattern(ida_pattern);
    if (pattern.empty() || image_size < pattern.size()) return 0;

    const auto* data = reinterpret_cast<const uint8_t*>(base);
    const size_t limit = image_size - pattern.size();

    for (size_t i = 0; i <= limit; ++i) {
        if (!IsReadableRange(base + i, pattern.size())) {
            i += 0x1000 - 1; // avança por página em regiões não mapeadas
            continue;
        }

        bool matched = true;
        for (size_t j = 0; j < pattern.size(); ++j) {
            if (!pattern[j].wildcard && data[i + j] != pattern[j].value) {
                matched = false;
                break;
            }
        }
        if (matched) {
            return base + i;
        }
    }
    return 0;
}

} // namespace Mem
