#include "crash.h"
#ifdef _WIN32
#include <windows.h>
#include <cstdio>

// The memory may be damaged at this point, so nothing here uses the heap.
static LONG WINAPI report(EXCEPTION_POINTERS* e) {
    static LONG once = 0;
    if (InterlockedExchange(&once, 1)) Sleep(INFINITE);   // another thread is already writing the report
    static wchar_t path[MAX_PATH + 32], module[MAX_PATH];
    static char text[8192];
    const DWORD length = GetModuleFileNameW(nullptr, path, MAX_PATH);
    if (length + 11 < MAX_PATH) lstrcpyW(path + length, L".crash.txt");
    int n = snprintf(text, sizeof text, "code %08lx, thread %lu\r\n", e->ExceptionRecord->ExceptionCode, GetCurrentThreadId());
    for (DWORD i = 0; i < e->ExceptionRecord->NumberParameters && i < 4; i++) n += snprintf(text + n, sizeof text - size_t(n), "parameter %llx\r\n", static_cast<unsigned long long>(e->ExceptionRecord->ExceptionInformation[i]));
    CONTEXT c = *e->ContextRecord;
    for (int depth = 0; depth < 48 && c.Rip; depth++) {
        DWORD64 base = 0;
        auto* f = RtlLookupFunctionEntry(c.Rip, &base, nullptr);
        HMODULE m = nullptr;
        GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, reinterpret_cast<LPCWSTR>(c.Rip), &m);
        module[0] = 0;
        if (m) GetModuleFileNameW(m, module, MAX_PATH);
        const wchar_t* name = module;
        for (const wchar_t* p = module; *p; p++) if (*p == L'\\') name = p + 1;
        n += snprintf(text + n, sizeof text - size_t(n), "%ls+%llx\r\n", name, static_cast<unsigned long long>(c.Rip - DWORD64(m)));
        if (n > int(sizeof text) - 400) break;
        if (!f) {   // a function without a frame: the return address is on the top of the stack
            if (depth || IsBadReadPtr(reinterpret_cast<void*>(c.Rsp), 8)) break;
            c.Rip = *reinterpret_cast<DWORD64*>(c.Rsp); c.Rsp += 8;
            continue;
        }
        void* data = nullptr; DWORD64 frame = 0;
        RtlVirtualUnwind(UNW_FLAG_NHANDLER, base, c.Rip, f, &c, &data, &frame, nullptr);
    }
    const HANDLE file = CreateFileW(path, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file != INVALID_HANDLE_VALUE) { DWORD done; WriteFile(file, text, DWORD(n), &done, nullptr); CloseHandle(file); }
    return EXCEPTION_EXECUTE_HANDLER;
}

void reportCrashes() { SetUnhandledExceptionFilter(report); }
#else
void reportCrashes() {}
#endif
