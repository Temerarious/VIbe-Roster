#pragma once

#include <windows.h>

#include <intrin.h>

#include <cstddef>

// Copies memory that may not be there. The compiler guards only calls inside __try: a copy written straight into
// the block (memcpy included) would take the game down, so the copy is a function that is never inlined.
__declspec(noinline) inline void raw_copy(void* out, const void* in, size_t n) {
    __movsb(static_cast<unsigned char*>(out), static_cast<const unsigned char*>(in), n);
}

__declspec(noinline) inline bool safe_copy(void* out, const void* in, size_t n) {
    __try {
        raw_copy(out, in, n);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}
