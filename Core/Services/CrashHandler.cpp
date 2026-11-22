#include "pch.h"
#include "Core/Services/CrashHandler.h"
#include "Core/Sdk/Text.h"
#include <dbghelp.h>
#include <cstdio>

#pragma comment(lib, "dbghelp.lib")

namespace one {

namespace {
wchar_t g_logDir[MAX_PATH] = {};

LONG WINAPI OnCrash(EXCEPTION_POINTERS* ep)
{
    static volatile LONG entered = 0;
    if (::InterlockedExchange(&entered, 1))
        return EXCEPTION_CONTINUE_SEARCH;
    const std::wstring stamp = NowStamp();
    const std::wstring base = std::wstring(g_logDir) + L"\\crash-" + stamp;

    // Minidump
    HANDLE f = ::CreateFileW((base + L".dmp").c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (f != INVALID_HANDLE_VALUE) {
        MINIDUMP_EXCEPTION_INFORMATION mi{ ::GetCurrentThreadId(), ep, FALSE };
        ::MiniDumpWriteDump(::GetCurrentProcess(), ::GetCurrentProcessId(), f, MiniDumpWithIndirectlyReferencedMemory, &mi,
                            nullptr, nullptr);
        ::CloseHandle(f);
    }

    // Call stack dạng chữ
    FILE* out = nullptr;
    if (_wfopen_s(&out, (base + L".txt").c_str(), L"w") == 0 && out) {
        fprintf(out, "OneSelf crash: code 0x%08lX at %p\n\n", ep->ExceptionRecord->ExceptionCode,
                ep->ExceptionRecord->ExceptionAddress);
        HANDLE proc = ::GetCurrentProcess();
        ::SymSetOptions(SYMOPT_LOAD_LINES | SYMOPT_UNDNAME | SYMOPT_DEFERRED_LOADS);
        ::SymInitialize(proc, nullptr, TRUE);
        CONTEXT ctx = *ep->ContextRecord;
        STACKFRAME64 sf{};
        sf.AddrPC.Offset = ctx.Rip;
        sf.AddrPC.Mode = AddrModeFlat;
        sf.AddrFrame.Offset = ctx.Rbp;
        sf.AddrFrame.Mode = AddrModeFlat;
        sf.AddrStack.Offset = ctx.Rsp;
        sf.AddrStack.Mode = AddrModeFlat;
        for (int i = 0; i < 48; ++i) {
            if (!::StackWalk64(IMAGE_FILE_MACHINE_AMD64, proc, ::GetCurrentThread(), &sf, &ctx, nullptr,
                               ::SymFunctionTableAccess64, ::SymGetModuleBase64, nullptr) ||
                !sf.AddrPC.Offset)
                break;
            char buf[sizeof(SYMBOL_INFO) + 512] = {};
            auto* sym = reinterpret_cast<SYMBOL_INFO*>(buf);
            sym->SizeOfStruct = sizeof(SYMBOL_INFO);
            sym->MaxNameLen = 511;
            DWORD64 disp = 0;
            const char* name = ::SymFromAddr(proc, sf.AddrPC.Offset, &disp, sym) ? sym->Name : "?";
            IMAGEHLP_LINE64 line{ sizeof(line) };
            DWORD ldisp = 0;
            if (::SymGetLineFromAddr64(proc, sf.AddrPC.Offset, &ldisp, &line))
                fprintf(out, "%2d  %s  (%s:%lu)\n", i, name, line.FileName, line.LineNumber);
            else
                fprintf(out, "%2d  %s  [%p]\n", i, name, reinterpret_cast<void*>(sf.AddrPC.Offset));
        }
        ::SymCleanup(proc);
        fclose(out);
    }
    return EXCEPTION_CONTINUE_SEARCH;
}
} // namespace

void InstallCrashHandler(const std::wstring& logDir)
{
    wcsncpy_s(g_logDir, logDir.c_str(), _TRUNCATE);
    ::SetUnhandledExceptionFilter(OnCrash);
}

} // namespace one
