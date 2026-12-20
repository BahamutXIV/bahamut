#include "debug.h"

#include "version.h"

#include <atomic>
#include <csignal>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <filesystem>
#include <string>
#include <system_error>
#include <typeinfo>

#include <cpptrace/cpptrace.hpp>
#include <cpptrace/formatting.hpp>

// windows.h must come before the SDK debug headers below. dbghelp.h carries
// the StackWalk64/Sym* family used by the crash stack walk and pulls in the
// MiniDumpWriteDump declarations; psapi.h backs the process memory query.
#include <windows.h>

#include <TlHelp32.h>
#include <crtdbg.h>
#include <dbghelp.h>
#include <intrin.h>
#include <process.h>
#include <psapi.h>
#include <winternl.h>

namespace bahamut::debug
{
namespace
{

// Longest path this file ever builds under the crash directory: the absolute
// prefix (up to MAX_PATH) plus the service name and stamp suffix.
constexpr size_t kMaxCrashPathLength = MAX_PATH + 64;

// Handler-frame count hidden from the abort/invalid-parameter stack captures,
// which walk a context captured earlier in HandleCrash rather than a
// faulting one.
constexpr size_t kHandlerSkipFrames = 2;

constexpr std::size_t kMaxStackFrames = 32;

// What kind of crash HandleCrash is reporting; distinguishes the exception
// case (has EXCEPTION_POINTERS from the OS) from the abort/invalid-parameter
// cases (only a captured CONTEXT).
enum class CrashKind
{
    Exception,
    Abort,
    InvalidParameter
};

// Handoff state from the faulting thread to the reporter thread. Plain
// globals rather than an atomic bundle: gOwnerThreadId's compare_exchange is
// the only synchronization primitive needed, since SetEvent/WaitForSingleObject
// already establish a happens-before edge between the writes below and the
// reporter thread's read of them.
std::atomic<DWORD>  gOwnerThreadId{ 0 };
DWORD               gFaultingThreadId{ 0 };
DWORD               gExceptionCode{ 0 };
CrashKind           gCrashKind{ CrashKind::Exception };
EXCEPTION_POINTERS* gExceptionInfo{ nullptr };
CONTEXT             gCapturedContext{};

std::string gServiceName;
ULONGLONG   gInstallTick{ 0 };

// Main thread identity, captured once at Init so the reporter can walk the
// main thread when a non-main thread faults. gMainThreadHandle is a duplicated
// real handle (GetCurrentThread returns a pseudo-handle valid only on the
// calling thread), suspendable from the reporter thread. Written once at Init,
// read-only afterward.
DWORD  gMainThreadId{ 0 };
HANDLE gMainThreadHandle{ nullptr };

// Absolute crash directory, resolved and created once at Init so the crash
// path never touches the filesystem before the dump is written. Populated by
// Init; read-only from every other thread afterward.
char gCrashDirPrefix[MAX_PATH]{};

// Prestarted reporter thread plumbing. gReporterReady is set once by Init
// before any handler is installed and never written again, so reading it at
// crash time from any thread is safe. gReporterReadyEvent is separate from
// gCrashEvent: it exists only to let Init confirm the reporter's one-time
// SymInitialize has finished before Init trusts the thread to answer a
// crash.
HANDLE gCrashEvent{ nullptr };
HANDLE gDoneEvent{ nullptr };
HANDLE gReporterReadyEvent{ nullptr };
bool   gReporterReady{ false };

const char* ExceptionCodeName(DWORD code)
{
    switch (code)
    {
        case EXCEPTION_ACCESS_VIOLATION:
            return "access violation";
        case EXCEPTION_STACK_OVERFLOW:
            return "stack overflow";
        case EXCEPTION_ILLEGAL_INSTRUCTION:
            return "illegal instruction";
        case EXCEPTION_INT_DIVIDE_BY_ZERO:
            return "int divide by zero";
        case 0xE06D7363:
            return "c++ exception";
        default:
            return "unhandled exception";
    }
}

std::string CpuBrandString()
{
    int cpuInfo[4]  = { 0, 0, 0, 0 };
    int maxExtended = 0;

    __cpuid(cpuInfo, static_cast<int>(0x80000000));
    maxExtended = cpuInfo[0];
    if (static_cast<unsigned int>(maxExtended) < 0x80000004u)
    {
        return "unknown";
    }

    char brand[0x40] = {};
    __cpuid(cpuInfo, static_cast<int>(0x80000002));
    std::memcpy(brand, cpuInfo, sizeof(cpuInfo));
    __cpuid(cpuInfo, static_cast<int>(0x80000003));
    std::memcpy(brand + 16, cpuInfo, sizeof(cpuInfo));
    __cpuid(cpuInfo, static_cast<int>(0x80000004));
    std::memcpy(brand + 32, cpuInfo, sizeof(cpuInfo));

    return std::string(brand);
}

int ProcessThreadCount()
{
    HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
    if (snapshot == INVALID_HANDLE_VALUE)
    {
        return -1;
    }

    const DWORD   pid = GetCurrentProcessId();
    THREADENTRY32 entry{};
    entry.dwSize = sizeof(entry);

    int count = 0;
    if (Thread32First(snapshot, &entry))
    {
        do
        {
            if (entry.th32OwnerProcessID == pid)
            {
                ++count;
            }
        } while (Thread32Next(snapshot, &entry));
    }

    CloseHandle(snapshot);
    return count;
}

struct OsVersionInfo
{
    ULONG major{ 0 };
    ULONG minor{ 0 };
    ULONG build{ 0 };
};

// GetVersionEx lies about the OS version once the process is not manifested
// for the running Windows release; RtlGetVersion does not, so it is resolved
// dynamically off ntdll instead of the deprecated Win32 accessor.
OsVersionInfo QueryOsVersion()
{
    OsVersionInfo info;

    HMODULE ntdll = GetModuleHandleW(L"ntdll.dll");
    if (ntdll == nullptr)
    {
        return info;
    }

    using RtlGetVersionFn = LONG(WINAPI*)(PRTL_OSVERSIONINFOW);
    auto* rtlGetVersion   = reinterpret_cast<RtlGetVersionFn>(reinterpret_cast<void*>(GetProcAddress(ntdll, "RtlGetVersion")));
    if (rtlGetVersion == nullptr)
    {
        return info;
    }

    RTL_OSVERSIONINFOW versionInfo{};
    versionInfo.dwOSVersionInfoSize = sizeof(versionInfo);
    if (rtlGetVersion(&versionInfo) == 0)
    {
        info.major = versionInfo.dwMajorVersion;
        info.minor = versionInfo.dwMinorVersion;
        info.build = versionInfo.dwBuildNumber;
    }

    return info;
}

struct MemoryInfo
{
    std::size_t processMib{ 0 };
    std::size_t systemUsedMib{ 0 };
    std::size_t systemTotalMib{ 0 };
};

MemoryInfo QueryMemoryInfo()
{
    MemoryInfo info;

    PROCESS_MEMORY_COUNTERS counters{};
    counters.cb = sizeof(counters);
    if (GetProcessMemoryInfo(GetCurrentProcess(), &counters, sizeof(counters)))
    {
        info.processMib = static_cast<std::size_t>(counters.WorkingSetSize / (1024 * 1024));
    }

    MEMORYSTATUSEX statusEx{};
    statusEx.dwLength = sizeof(statusEx);
    if (GlobalMemoryStatusEx(&statusEx))
    {
        info.systemTotalMib = static_cast<std::size_t>(statusEx.ullTotalPhys / (1024 * 1024));
        info.systemUsedMib  = static_cast<std::size_t>((statusEx.ullTotalPhys - statusEx.ullAvailPhys) / (1024 * 1024));
    }

    return info;
}

// Faulting module name and offset, resolved from the SEH exception address;
// the module handle itself is the module's load base, so the offset is a
// plain pointer difference.
void FormatFaultAddress(std::FILE* reportFile, void* faultAddress)
{
    HMODULE moduleHandle = nullptr;
    GetModuleHandleExA(
        GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
        reinterpret_cast<LPCSTR>(faultAddress),
        &moduleHandle);

    char        modulePath[MAX_PATH] = {};
    const char* moduleName           = "unknown";
    if (moduleHandle != nullptr && GetModuleFileNameA(moduleHandle, modulePath, MAX_PATH) > 0)
    {
        const char* lastSlash = std::strrchr(modulePath, '\\');
        moduleName            = lastSlash != nullptr ? lastSlash + 1 : modulePath;
    }

    const uintptr_t offset = moduleHandle != nullptr
                                 ? reinterpret_cast<uintptr_t>(faultAddress) - reinterpret_cast<uintptr_t>(moduleHandle)
                                 : 0;

    std::fprintf(reportFile, "fault address: %p (%s+0x%zx)\n", faultAddress, moduleName, offset);
}

std::string FormatReadableTime(const SYSTEMTIME& localTime)
{
    char buffer[32];
    std::snprintf(buffer, sizeof(buffer), "%04d-%02d-%02d %02d:%02d:%02d", localTime.wYear, localTime.wMonth, localTime.wDay, localTime.wHour, localTime.wMinute, localTime.wSecond);
    return buffer;
}

// Writes a fixed message plus a manually formatted decimal value straight to
// the stderr handle. Used only where a CreateFileA failure means the dump
// attempt could not even start, so the failure signal must not depend on CRT
// stdio (buffering, locking, or allocation) that a degraded process might not
// be able to service.
void WriteRawStderrLine(const char* prefix, DWORD value)
{
    char   buffer[96];
    size_t length = 0;

    for (const char* p = prefix; *p != '\0' && length < sizeof(buffer) - 2; ++p)
    {
        buffer[length++] = *p;
    }

    char  digits[10];
    int   digitCount = 0;
    DWORD remaining  = value;
    do
    {
        digits[digitCount++] = static_cast<char>('0' + (remaining % 10));
        remaining /= 10;
    } while (remaining != 0 && digitCount < static_cast<int>(sizeof(digits)));

    while (digitCount > 0 && length < sizeof(buffer) - 2)
    {
        buffer[length++] = digits[--digitCount];
    }
    buffer[length++] = '\n';

    DWORD written = 0;
    WriteFile(GetStdHandle(STD_ERROR_HANDLE), buffer, static_cast<DWORD>(length), &written, nullptr);
}

// Same rationale as WriteRawStderrLine, for the case where the value to
// report is a path rather than a number: fopen_s has already failed once, so
// the failure signal takes the one path that does not also depend on CRT
// stdio.
void WriteRawStderrText(const char* prefix, const char* text)
{
    DWORD written = 0;
    WriteFile(GetStdHandle(STD_ERROR_HANDLE), prefix, static_cast<DWORD>(std::strlen(prefix)), &written, nullptr);
    WriteFile(GetStdHandle(STD_ERROR_HANDLE), text, static_cast<DWORD>(std::strlen(text)), &written, nullptr);
    WriteFile(GetStdHandle(STD_ERROR_HANDLE), "\r\n", 2, &written, nullptr);
}

// Starts the process-wide dbghelp session that the stack walk's
// SymFunctionTableAccess64/SymGetModuleBase64 callbacks need; cpptrace keeps
// its own separate session for address resolution. Normally runs once via
// the reporter warm-up; on the no-reporter fallback the first call happens
// on the faulting thread at crash time, where a failure degrades the walk
// to "<no frames captured>" rather than blocking the report.
bool EnsureSymSession()
{
    static const bool initialized = SymInitialize(GetCurrentProcess(), nullptr, TRUE) != FALSE;
    return initialized;
}

// One-time dbghelp setup, run off the crash path: the walk's symbol session
// plus a throwaway one-frame resolve that makes cpptrace do its own lazy
// initialization now rather than under fault conditions. Returns false when
// either leg failed, in which case the reporter must not signal readiness
// and Init's bounded wait arms the in-place fallback instead.
bool WarmResolver()
{
    const bool symSessionUp = EnsureSymSession();
    try
    {
        return symSessionUp && !cpptrace::generate_trace(0, 1).empty();
    }
    catch (...)
    {
        return false;
    }
}

// Formatter for the report's stack section: the report writes its own
// "stack:" label, so the built-in header is suppressed.
const cpptrace::formatter& TraceFormatter()
{
    static const auto formatter = cpptrace::formatter{}
                                      .header("")
                                      .symbols(cpptrace::formatter::symbol_mode::pruned);
    return formatter;
}

// Walks the faulting thread's stack and resolves the addresses with
// cpptrace, which has no cross-thread capture API of its own. The walk is a
// documented StackWalk64 loop over the faulting thread's real handle plus a
// copy of its captured context; it normally runs on the reporter thread
// while the faulting thread sits blocked on gDoneEvent, and in the
// no-reporter fallback it runs on the (self-owned) faulting thread. Only the
// collected addresses go through cpptrace.
cpptrace::stacktrace CaptureFaultingThreadTrace(EXCEPTION_POINTERS* exceptionInfo, const CONTEXT* capturedContext)
{
    if (!EnsureSymSession())
    {
        return {};
    }

    // StackWalk64 rewrites the context it walks, so it gets a copy; the
    // handoff globals keep the original fault context.
    CONTEXT context = exceptionInfo != nullptr ? *exceptionInfo->ContextRecord : *capturedContext;

    HANDLE faultingThread = OpenThread(THREAD_GET_CONTEXT | THREAD_QUERY_INFORMATION, FALSE, gFaultingThreadId);
    if (faultingThread == nullptr)
    {
        return {};
    }

    STACKFRAME64 frame{};
    frame.AddrPC.Mode    = AddrModeFlat;
    frame.AddrFrame.Mode = AddrModeFlat;
    frame.AddrStack.Mode = AddrModeFlat;
#if defined(_M_ARM64)
    const DWORD machineType = IMAGE_FILE_MACHINE_ARM64;
    frame.AddrPC.Offset     = context.Pc;
    frame.AddrFrame.Offset  = context.Fp;
    frame.AddrStack.Offset  = context.Sp;
#else
    const DWORD machineType = IMAGE_FILE_MACHINE_AMD64;
    frame.AddrPC.Offset     = context.Rip;
    frame.AddrFrame.Offset  = context.Rbp;
    frame.AddrStack.Offset  = context.Rsp;
#endif

    cpptrace::raw_trace rawTrace;
    while (rawTrace.frames.size() < kMaxStackFrames)
    {
        if (!StackWalk64(machineType, GetCurrentProcess(), faultingThread, &frame, &context, nullptr, SymFunctionTableAccess64, SymGetModuleBase64, nullptr) ||
            frame.AddrPC.Offset == 0)
        {
            break;
        }

        // The first frame's PC is the faulting instruction itself; every
        // later PC is a return address pointing one past its call, so it is
        // pulled back inside the call for symbolization.
        const bool isTopFrame = rawTrace.frames.empty();
        rawTrace.frames.push_back(static_cast<cpptrace::frame_ptr>(frame.AddrPC.Offset) - (isTopFrame ? 0 : 1));
    }

    CloseHandle(faultingThread);

    if (exceptionInfo == nullptr && rawTrace.frames.size() > kHandlerSkipFrames)
    {
        rawTrace.frames.erase(rawTrace.frames.begin(), rawTrace.frames.begin() + kHandlerSkipFrames);
    }

    try
    {
        return rawTrace.resolve();
    }
    catch (...)
    {
        return {};
    }
}

// SEH-guarded read of a pointer-sized value off a suspended thread's stack,
// used for the x64 leaf-frame case where the return address sits at [Rsp]. A
// corrupt or JIT leaf frame with an unmapped Rsp must end the walk, not fault
// the reporter thread. No C++ objects with destructors, so it can host
// __try/__except.
bool ReadStackSlot(DWORD64 address, DWORD64& value)
{
    __try
    {
        value = *reinterpret_cast<const DWORD64*>(address);
        return true;
    }
    __except (EXCEPTION_EXECUTE_HANDLER)
    {
        return false;
    }
}

// Walks the MAIN thread when a non-main thread faulted. The thread is suspended
// for a consistent stack, and a suspended thread may hold the heap lock, so the
// walk uses RtlLookupFunctionEntry/RtlVirtualUnwind rather than StackWalk64
// (deferred symbol loads allocate). Nothing allocates between SuspendThread and
// ResumeThread: the frame buffer is pre-reserved and resolve() runs after resume.
// Returns empty when the handle is missing or the walk yields nothing. x64/ARM64 only.
cpptrace::stacktrace CaptureMainThreadTrace()
{
    if (gMainThreadHandle == nullptr)
    {
        return {};
    }

    cpptrace::raw_trace rawTrace;
    rawTrace.frames.reserve(kMaxStackFrames);

    if (SuspendThread(gMainThreadHandle) == static_cast<DWORD>(-1))
    {
        return {};
    }

    CONTEXT context{};
    context.ContextFlags = CONTEXT_FULL;
    if (GetThreadContext(gMainThreadHandle, &context))
    {
        // A stack-local lookup cache; keeps repeated RtlLookupFunctionEntry
        // calls off the process-wide inverted-function-table lock during the
        // suspend window.
        UNWIND_HISTORY_TABLE historyTable{};

        while (rawTrace.frames.size() < kMaxStackFrames)
        {
#if defined(_M_ARM64)
            const DWORD64 programCounter = context.Pc;
            const DWORD64 stackPointer   = context.Sp;
#else
            const DWORD64 programCounter = context.Rip;
            const DWORD64 stackPointer   = context.Rsp;
#endif
            if (programCounter == 0)
            {
                break;
            }

            // Top frame is the thread's current instruction; later frames are
            // return addresses pulled back inside their call for symbolization,
            // as in the faulting-thread walk.
            const bool isTopFrame = rawTrace.frames.empty();
            rawTrace.frames.push_back(static_cast<cpptrace::frame_ptr>(programCounter) - (isTopFrame ? 0 : 1));

            DWORD64           imageBase     = 0;
            PRUNTIME_FUNCTION functionEntry = RtlLookupFunctionEntry(programCounter, &imageBase, &historyTable);
            if (functionEntry == nullptr)
            {
#if defined(_M_ARM64)
                // On ARM64 a missing entry ends the walk: the leaf return is in
                // the link register, which only RtlVirtualUnwind consumes.
                break;
#else
                // x64 leaf function: the return address is at the top of the
                // stack. The read is SEH-guarded so a corrupt leaf frame ends
                // the walk instead of faulting the reporter.
                DWORD64 returnAddress = 0;
                if (!ReadStackSlot(stackPointer, returnAddress) || returnAddress == 0)
                {
                    break;
                }
                context.Rip = returnAddress;
                context.Rsp = stackPointer + sizeof(DWORD64);
                continue;
#endif
            }

            PVOID   handlerData      = nullptr;
            DWORD64 establisherFrame = 0;
            RtlVirtualUnwind(UNW_FLAG_NHANDLER, imageBase, programCounter, functionEntry, &context, &handlerData, &establisherFrame, nullptr);

#if defined(_M_ARM64)
            if (context.Sp <= stackPointer)
#else
            if (context.Rsp <= stackPointer)
#endif
            {
                // Unwind did not advance the stack; stop rather than loop.
                break;
            }
        }
    }

    ResumeThread(gMainThreadHandle);

    try
    {
        return rawTrace.resolve();
    }
    catch (...)
    {
        return {};
    }
}

struct DumpResult
{
    bool  success{ false };
    DWORD error{ 0 };
};

// Writes the minidump. Runs on the reporter thread, before any other report
// work, so the artifact most likely to survive a corrupted process exists as
// early as possible; the failure path avoids CRT stdio for the same reason.
DumpResult WriteMiniDump(const char* dumpPath, EXCEPTION_POINTERS* exceptionInfo, DWORD faultingThreadId)
{
    DumpResult result;

    HANDLE dumpFile = CreateFileA(
        dumpPath, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (dumpFile == INVALID_HANDLE_VALUE)
    {
        result.error = GetLastError();
        WriteRawStderrLine("bahamut crash dump: CreateFileA failed, error ", result.error);
        return result;
    }

    MINIDUMP_EXCEPTION_INFORMATION  dumpExceptionInfo{};
    MINIDUMP_EXCEPTION_INFORMATION* dumpExceptionInfoPtr = nullptr;
    if (exceptionInfo != nullptr)
    {
        dumpExceptionInfo.ThreadId          = faultingThreadId;
        dumpExceptionInfo.ExceptionPointers = exceptionInfo;
        dumpExceptionInfo.ClientPointers    = FALSE;
        dumpExceptionInfoPtr                = &dumpExceptionInfo;
    }

    const BOOL wrote = MiniDumpWriteDump(
        GetCurrentProcess(), GetCurrentProcessId(), dumpFile, MiniDumpWithIndirectlyReferencedMemory, dumpExceptionInfoPtr, nullptr, nullptr);
    result.success = wrote != FALSE;
    result.error   = result.success ? 0 : GetLastError();
    CloseHandle(dumpFile);

    if (!result.success)
    {
        // A failed write can still leave a truncated .dmp; delete it so no
        // misleading artifact remains. The dump attempt is over either way,
        // so CRT stdio is fine here.
        DeleteFileA(dumpPath);
        std::fprintf(stderr, "dump failed: MiniDumpWriteDump error %lu\n", result.error);
    }

    return result;
}

// For an access violation, ExceptionInformation[0] is the access type
// (0 read, 1 write, 8 execute/DEP) and [1] is the faulting data address.
// Turns the bare fault into a read/write/execute plus that address, flagging
// the low 64 KiB (the reserved null region on Windows) as a null-pointer
// dereference rather than a wild pointer.
void FormatAccessViolationDetail(std::FILE* reportFile, const EXCEPTION_RECORD* record)
{
    if (record->ExceptionCode != EXCEPTION_ACCESS_VIOLATION || record->NumberParameters < 2)
    {
        return;
    }

    const ULONG_PTR accessType    = record->ExceptionInformation[0];
    const ULONG_PTR accessAddress = record->ExceptionInformation[1];

    const char* accessKind = "unknown";
    switch (accessType)
    {
        case 0:
            accessKind = "read";
            break;
        case 1:
            accessKind = "write";
            break;
        case 8:
            accessKind = "execute";
            break;
        default:
            break;
    }

    const char* classification = accessAddress < 0x10000 ? " (null dereference)" : "";

    std::fprintf(reportFile, "access: %s at 0x%016llx%s\n", accessKind, static_cast<unsigned long long>(accessAddress), classification);
}

// Minimal MSVC C++-exception ABI layout (subset of <ehdata.h>), enough to
// recover the thrown object's type and message from a 0xe06d7363 record. On
// x64/ARM64 the pointer-sized fields below are image-relative 32-bit values;
// the image base is ExceptionInformation[3].
struct EhThrowInfo
{
    unsigned int attributes;
    int          pmfnUnwind;
    int          pForwardCompat;
    int          pCatchableTypeArray;
};

struct EhCatchableTypeArray
{
    int nCatchableTypes;
    int arrayOfCatchableTypes[1];
};

struct EhPmd
{
    int mdisp;
    int pdisp;
    int vdisp;
};

struct EhCatchableType
{
    unsigned int properties;
    int          pType;
    EhPmd        thisDisplacement;
    int          sizeOrOffset;
    int          copyFunction;
};

// Layout-compatible with std::type_info, so name() reads the undecorated type
// without a separate demangler.
struct EhTypeDescriptor
{
    const void* pVFTable;
    void*       spare;
    char        name[1];
};

// Recovers the thrown type name and, when catchable as std::exception, its what()
// message from an in-flight MSVC C++ exception into the caller's buffers. Returns
// false (buffers empty) when the record is not a decodable C++ throw. SEH-guarded
// because the ThrowInfo graph is walked through raw image-relative pointers, so a
// malformed record yields no detail line instead of faulting the reporter. Free of
// C++ objects with destructors so it can host __try/__except.
bool DecodeCppExceptionDetail(EXCEPTION_POINTERS* exceptionInfo, char* typeName, size_t typeCap, char* whatMessage, size_t whatCap)
{
    typeName[0]    = '\0';
    whatMessage[0] = '\0';

    if (exceptionInfo == nullptr)
    {
        return false;
    }

    const EXCEPTION_RECORD* record = exceptionInfo->ExceptionRecord;

    // 0xe06d7363 is the SEH code the MSVC ABI raises for a C++ throw; the
    // 4-parameter form (magic, object, ThrowInfo, image base) is the
    // x64/ARM64 layout this build uses. The 3-parameter x86 form is not built
    // here and is left undecoded. The magic spans 0x19930520..0x19930522
    // across MSVC EH revisions; the leading ThrowInfo fields read below are
    // identical in all three.
    const ULONG_PTR throwMagic = record->NumberParameters >= 1 ? record->ExceptionInformation[0] : 0;
    if (record->ExceptionCode != 0xe06d7363u || record->NumberParameters < 4 || throwMagic < 0x19930520u || throwMagic > 0x19930522u)
    {
        return false;
    }

    __try
    {
        const ULONG_PTR* info      = record->ExceptionInformation;
        void*            object    = reinterpret_cast<void*>(info[1]);
        const auto*      throwInfo = reinterpret_cast<const EhThrowInfo*>(info[2]);
        const ULONG_PTR  base      = info[3];

        if (object == nullptr || throwInfo == nullptr || throwInfo->pCatchableTypeArray == 0)
        {
            return false;
        }

        const auto* catchables = reinterpret_cast<const EhCatchableTypeArray*>(base + static_cast<ULONG_PTR>(throwInfo->pCatchableTypeArray));
        if (catchables->nCatchableTypes <= 0)
        {
            return false;
        }

        // The most-derived type is first; report its readable name.
        const auto* mostDerived     = reinterpret_cast<const EhCatchableType*>(base + static_cast<ULONG_PTR>(catchables->arrayOfCatchableTypes[0]));
        const auto* mostDerivedType = reinterpret_cast<const EhTypeDescriptor*>(base + static_cast<ULONG_PTR>(mostDerived->pType));
        strncpy_s(typeName, typeCap, reinterpret_cast<const std::type_info*>(mostDerivedType)->name(), _TRUNCATE);

        // If the object is catchable as std::exception, adjust the object
        // pointer by that base's displacement and read what(). A virtual
        // std::exception base (pdisp != -1) is skipped; the standard exception
        // hierarchy never uses one.
        for (int i = 0; i < catchables->nCatchableTypes; ++i)
        {
            const auto* catchable = reinterpret_cast<const EhCatchableType*>(base + static_cast<ULONG_PTR>(catchables->arrayOfCatchableTypes[i]));
            const auto* type      = reinterpret_cast<const EhTypeDescriptor*>(base + static_cast<ULONG_PTR>(catchable->pType));
            if (std::strcmp(type->name, ".?AVexception@std@@") == 0)
            {
                if (catchable->thisDisplacement.pdisp == -1)
                {
                    const char* subobject   = static_cast<const char*>(object) + catchable->thisDisplacement.mdisp;
                    const auto* asException = reinterpret_cast<const std::exception*>(subobject);
                    const char* what        = asException->what();
                    if (what != nullptr)
                    {
                        strncpy_s(whatMessage, whatCap, what, _TRUNCATE);
                    }
                }
                break;
            }
        }

        return true;
    }
    __except (EXCEPTION_EXECUTE_HANDLER)
    {
        typeName[0]    = '\0';
        whatMessage[0] = '\0';
        return false;
    }
}

// Adds an "exception detail:" line naming the thrown C++ type and, when
// available, its what() message. No-op for non-C++-exception crashes.
void FormatCppExceptionDetail(std::FILE* reportFile, EXCEPTION_POINTERS* exceptionInfo)
{
    char typeName[256]    = {};
    char whatMessage[512] = {};
    if (!DecodeCppExceptionDetail(exceptionInfo, typeName, sizeof(typeName), whatMessage, sizeof(whatMessage)) || typeName[0] == '\0')
    {
        return;
    }

    if (whatMessage[0] != '\0')
    {
        std::fprintf(reportFile, "exception detail: %s: %s\n", typeName, whatMessage);
    }
    else
    {
        std::fprintf(reportFile, "exception detail: %s\n", typeName);
    }
}

void WriteCrashText(
    std::FILE* reportFile, const char* exceptionCodeText, const char* exceptionName, EXCEPTION_POINTERS* exceptionInfo, CONTEXT* capturedContext, const char* reportPath, const char* dumpPath, const DumpResult& dumpResult, const SYSTEMTIME& localTime, double uptimeSeconds)
{
    std::fprintf(reportFile, "bahamut crash report\n");
    std::fprintf(reportFile, "service: %s\n", gServiceName.c_str());
    std::fprintf(reportFile, "exception: %s %s\n", exceptionCodeText, exceptionName);

    if (exceptionInfo != nullptr)
    {
        FormatFaultAddress(reportFile, exceptionInfo->ExceptionRecord->ExceptionAddress);
        FormatAccessViolationDetail(reportFile, exceptionInfo->ExceptionRecord);
        FormatCppExceptionDetail(reportFile, exceptionInfo);
    }

    std::fprintf(reportFile, "thread: %lu\n", gFaultingThreadId);

    char processPath[MAX_PATH] = {};
    GetModuleFileNameA(nullptr, processPath, MAX_PATH);
    std::fprintf(reportFile, "process: %s\n", processPath);

    std::fprintf(reportFile, "report: %s\n", reportPath);
    if (dumpResult.success)
    {
        std::fprintf(reportFile, "dump: %s\n", dumpPath);
    }
    else
    {
        std::fprintf(reportFile, "dump: failed error %lu\n", dumpResult.error);
    }
    std::fprintf(reportFile, "time: %s\n", FormatReadableTime(localTime).c_str());
    std::fprintf(reportFile, "uptime seconds: %.3f\n", uptimeSeconds);
    std::fprintf(reportFile, "cpu: %s\n", CpuBrandString().c_str());
    std::fprintf(reportFile, "threads: %d\n", ProcessThreadCount());

    const OsVersionInfo osVersion = QueryOsVersion();
    std::fprintf(reportFile, "os version: %lu.%lu.%lu\n", osVersion.major, osVersion.minor, osVersion.build);

    const MemoryInfo memoryInfo = QueryMemoryInfo();
    std::fprintf(reportFile, "memory mib: process=%zu system=%zu/%zu\n", memoryInfo.processMib, memoryInfo.systemUsedMib, memoryInfo.systemTotalMib);

    std::fprintf(reportFile, "branch: %.*s\n", static_cast<int>(bahamut::ProjectBranch().size()), bahamut::ProjectBranch().data());
    std::fprintf(reportFile, "commit: %.*s %.*s\n", static_cast<int>(bahamut::ProjectVersion().size()), bahamut::ProjectVersion().data(), static_cast<int>(bahamut::ProjectCommitDate().size()), bahamut::ProjectCommitDate().data());

    std::fprintf(reportFile, "\nstack:\n");
    std::fflush(reportFile);

    const cpptrace::stacktrace stackTrace = CaptureFaultingThreadTrace(exceptionInfo, capturedContext);
    if (stackTrace.empty())
    {
        std::fprintf(reportFile, "  <no frames captured>\n");
    }
    else
    {
        std::fprintf(reportFile, "%s\n", TraceFormatter().format(stackTrace).c_str());
    }
    std::fflush(reportFile);

    // When a non-main thread faulted, the faulting stack above rarely reaches
    // the main thread, so add its stack too. The suspend/walk/resume happens
    // inside CaptureMainThreadTrace; the resolve and these fprintf calls run
    // only after the main thread is resumed, so the reporter never allocates
    // or takes the CRT stdio lock while the main thread is suspended.
    if (gFaultingThreadId != gMainThreadId && gMainThreadHandle != nullptr)
    {
        std::fprintf(reportFile, "\nmain thread stack:\n");
        std::fflush(reportFile);

        const cpptrace::stacktrace mainThreadTrace = CaptureMainThreadTrace();
        if (mainThreadTrace.empty())
        {
            std::fprintf(reportFile, "  <no frames captured>\n");
        }
        else
        {
            std::fprintf(reportFile, "%s\n", TraceFormatter().format(mainThreadTrace).c_str());
        }
        std::fflush(reportFile);
    }
}

// The reporter-side sequence: dump first, then the text report, using the
// handoff globals a faulting thread published before signaling gCrashEvent.
// Shared by the prestarted reporter thread and the in-thread fallback.
void RunReport()
{
    SYSTEMTIME localTime{};
    GetLocalTime(&localTime);

    char stamp[32];
    std::snprintf(stamp, sizeof(stamp), "%04d%02d%02d-%02d%02d%02d-%03d-p%lu", localTime.wYear, localTime.wMonth, localTime.wDay, localTime.wHour, localTime.wMinute, localTime.wSecond, localTime.wMilliseconds, static_cast<unsigned long>(GetCurrentProcessId()));

    char reportPath[kMaxCrashPathLength];
    std::snprintf(reportPath, sizeof(reportPath), "%s%s-crash-%s.log", gCrashDirPrefix, gServiceName.c_str(), stamp);

    char dumpPath[kMaxCrashPathLength];
    std::snprintf(dumpPath, sizeof(dumpPath), "%s%s-crash-%s.dmp", gCrashDirPrefix, gServiceName.c_str(), stamp);

    const DumpResult dumpResult = WriteMiniDump(dumpPath, gExceptionInfo, gFaultingThreadId);

    const double uptimeSeconds = static_cast<double>(GetTickCount64() - gInstallTick) / 1000.0;

    char        codeText[16];
    const char* exceptionName = "";
    switch (gCrashKind)
    {
        case CrashKind::Abort:
            std::snprintf(codeText, sizeof(codeText), "n/a");
            exceptionName = "abort";
            break;
        case CrashKind::InvalidParameter:
            std::snprintf(codeText, sizeof(codeText), "n/a");
            exceptionName = "invalid parameter";
            break;
        case CrashKind::Exception:
        default:
            std::snprintf(codeText, sizeof(codeText), "0x%08lx", static_cast<unsigned long>(gExceptionCode));
            exceptionName = ExceptionCodeName(gExceptionCode);
            break;
    }

    std::FILE* reportFile = nullptr;
    fopen_s(&reportFile, reportPath, "w+");
    if (reportFile == nullptr)
    {
        WriteRawStderrText("bahamut crash report: fopen_s failed for ", reportPath);
        return;
    }

    WriteCrashText(reportFile, codeText, exceptionName, gExceptionInfo, &gCapturedContext, reportPath, dumpPath, dumpResult, localTime, uptimeSeconds);

    std::fflush(reportFile);
    std::rewind(reportFile);

    char        buffer[4096];
    std::size_t bytesRead = 0;
    while ((bytesRead = std::fread(buffer, 1, sizeof(buffer), reportFile)) > 0)
    {
        std::fwrite(buffer, 1, bytesRead, stderr);
    }
    std::fflush(stderr);
    std::fclose(reportFile);
}

// Runs for the lifetime of the process. The dbghelp warm-up runs here, off
// the crash path, so a crashed process never has to do it under fault
// conditions. gReporterReadyEvent is signaled only after the warm-up
// succeeds, so Init knows exactly when this thread is safe to hand a crash
// to; on warm-up failure the thread exits unready, Init's bounded wait
// expires, and the in-place fallback is armed instead.
DWORD WINAPI ReporterThreadProc(LPVOID)
{
    if (!WarmResolver())
    {
        std::fprintf(stderr, "crash reporter: symbol warm-up failed\n");
        return 0;
    }

    SetEvent(gReporterReadyEvent);

    WaitForSingleObject(gCrashEvent, INFINITE);
    RunReport();
    SetEvent(gDoneEvent);
    return 0;
}

// Entry point for all three crash sources. Kept minimal on the faulting
// thread: no allocation, no CRT stdio, no filesystem access, since a
// corrupted heap, a held CRT lock, or a blown stack must not be able to
// prevent the handoff to the reporter thread.
void HandleCrash(CrashKind kind, DWORD exceptionCode, EXCEPTION_POINTERS* exceptionInfo)
{
    const DWORD selfId        = GetCurrentThreadId();
    DWORD       expectedOwner = 0;
    if (!gOwnerThreadId.compare_exchange_strong(expectedOwner, selfId))
    {
        if (expectedOwner == selfId)
        {
            // Re-faulted on the fallback path while reporting in place (with
            // the reporter thread running, the owner only ever waits). Parking
            // would hang forever. Kill immediately: no CRT, no allocation,
            // just the raw API.
            TerminateProcess(GetCurrentProcess(), 3);
        }

        // Only the owner may terminate the process; a loser that returned
        // here would race the owner's still-in-progress report with its own
        // teardown. Park it here forever instead.
        for (;;)
        {
            Sleep(INFINITE);
        }
    }

    gFaultingThreadId = selfId;
    gExceptionCode    = exceptionCode;
    gCrashKind        = kind;
    gExceptionInfo    = exceptionInfo;

    if (exceptionInfo == nullptr)
    {
        RtlCaptureContext(&gCapturedContext);
    }

    if (gReporterReady)
    {
        SetEvent(gCrashEvent);
        // Bounded so a reporter wedged on a lock the faulting thread holds
        // cannot stall an unattended service's crash-restart loop; the dump
        // is written seconds in, long before this expires.
        WaitForSingleObject(gDoneEvent, 30000);
        return;
    }

    // Init could not stand up the prestarted reporter thread (event or
    // thread creation failed); fall back to reporting in place on the
    // faulting thread, accepting the heap/CRT/filesystem risk the reporter
    // thread exists specifically to avoid, since there is no alternative.
    RunReport();
}

LONG WINAPI TopLevelExceptionFilter(EXCEPTION_POINTERS* exceptionInfo)
{
    HandleCrash(CrashKind::Exception, exceptionInfo->ExceptionRecord->ExceptionCode, exceptionInfo);
    return EXCEPTION_EXECUTE_HANDLER;
}

void AbortSignalHandler(int)
{
    HandleCrash(CrashKind::Abort, 0, nullptr);
    _exit(3);
}

void __cdecl InvalidParameterHandler(const wchar_t*, const wchar_t*, const wchar_t*, unsigned int, uintptr_t)
{
    HandleCrash(CrashKind::InvalidParameter, 0, nullptr);
    _exit(3);
}

} // namespace

void Init(const std::string& serviceName)
{
    gServiceName = serviceName;
    gInstallTick = GetTickCount64();

    // The crash machinery below (directory, events, reporter thread,
    // installed handlers) is process-wide and lives for the process
    // lifetime by design; a process that constructs more than one
    // Application (e.g. application_log_tests.cpp) must not accumulate a
    // fresh reporter thread and a fresh set of handles per instance. Only
    // the service-name/uptime refresh above runs on a later call.
    static std::atomic_flag machineryInitialized = ATOMIC_FLAG_INIT;
    if (machineryInitialized.test_and_set())
    {
        return;
    }

    // Init runs on the service's main thread; record it so the reporter can
    // walk it when a worker thread faults. GetCurrentThread returns a
    // pseudo-handle valid only here, so duplicate it into a real handle the
    // reporter thread can suspend and inspect. The handle lives for the
    // process lifetime, like the reporter thread.
    gMainThreadId = GetCurrentThreadId();
    DuplicateHandle(GetCurrentProcess(), GetCurrentThread(), GetCurrentProcess(), &gMainThreadHandle, 0, FALSE, DUPLICATE_SAME_ACCESS);

    std::error_code             absoluteError;
    const std::filesystem::path crashDir = std::filesystem::absolute(std::filesystem::path("logs") / "crash", absoluteError);
    if (absoluteError)
    {
        std::fprintf(stderr, "crash dir: failed to resolve absolute path: %s\n", absoluteError.message().c_str());
    }
    else
    {
        std::error_code createError;
        std::filesystem::create_directories(crashDir, createError);
        if (createError)
        {
            std::fprintf(stderr, "crash dir: failed to create %s: %s\n", crashDir.string().c_str(), createError.message().c_str());
        }

        std::string prefix = crashDir.string();
        if (!prefix.empty() && prefix.back() != '\\' && prefix.back() != '/')
        {
            prefix.push_back('\\');
        }
        strncpy_s(gCrashDirPrefix, sizeof(gCrashDirPrefix), prefix.c_str(), _TRUNCATE);
    }

    // Three manual-reset events hand a crash off to the prestarted reporter
    // thread: gCrashEvent wakes it, gDoneEvent lets the faulting thread know
    // the report is complete (or it can give up after the timeout), and
    // gReporterReadyEvent confirms the reporter's one-time SymInitialize has
    // finished before this function trusts the thread to answer a crash.
    gCrashEvent         = CreateEventA(nullptr, TRUE, FALSE, nullptr);
    gDoneEvent          = CreateEventA(nullptr, TRUE, FALSE, nullptr);
    gReporterReadyEvent = CreateEventA(nullptr, TRUE, FALSE, nullptr);

    bool reporterReady   = false;
    bool reporterStarted = false;
    if (gCrashEvent != nullptr && gDoneEvent != nullptr && gReporterReadyEvent != nullptr)
    {
        HANDLE reporterThread = CreateThread(nullptr, 0, &ReporterThreadProc, nullptr, 0, nullptr);
        if (reporterThread != nullptr)
        {
            // The thread runs detached for the process lifetime; nothing
            // ever waits on this handle.
            CloseHandle(reporterThread);
            reporterStarted = true;

            // Bounded so a crash landing before the reporter finishes its
            // one-time SymInitialize cannot deadlock this decision: the
            // faulting thread could be holding the heap lock the reporter's
            // own allocations then need, so waiting forever here is not an
            // option.
            if (WaitForSingleObject(gReporterReadyEvent, 5000) == WAIT_OBJECT_0)
            {
                reporterReady = true;
            }
            else
            {
                std::fprintf(stderr, "crash reporter: reporter thread did not become ready in time\n");
            }
        }
        else
        {
            std::fprintf(stderr, "crash reporter: CreateThread failed, error %lu\n", GetLastError());
        }
    }
    else
    {
        std::fprintf(stderr, "crash reporter: CreateEventA failed, error %lu\n", GetLastError());
    }

    // Only safe to close the events when no thread was ever started to use
    // them. A thread that exists but was merely slow to become ready is left
    // alone with its (still valid) handles rather than racing its own
    // SetEvent/WaitForSingleObject calls against handles this function just
    // closed; it parks on gCrashEvent forever since gReporterReady stays
    // false for the rest of the process.
    if (!reporterStarted)
    {
        if (gCrashEvent != nullptr)
        {
            CloseHandle(gCrashEvent);
            gCrashEvent = nullptr;
        }
        if (gDoneEvent != nullptr)
        {
            CloseHandle(gDoneEvent);
            gDoneEvent = nullptr;
        }
        if (gReporterReadyEvent != nullptr)
        {
            CloseHandle(gReporterReadyEvent);
            gReporterReadyEvent = nullptr;
        }
    }
    gReporterReady = reporterReady;

    // Unattended service processes must die on a crash, not pop a dialog and
    // wait for an operator who is not there. In a Debug CRT, an invalid
    // parameter first routes through _CrtDbgReport before reaching the
    // handler below; without this, that is a blocking assertion dialog.
    // The _CrtSetReportMode calls below redirect debug-CRT assert/error
    // dialogs to stderr process-wide instead, for the same reason.
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);
    _set_abort_behavior(0, _WRITE_ABORT_MSG | _CALL_REPORTFAULT);
    _CrtSetReportMode(_CRT_ASSERT, _CRTDBG_MODE_FILE);
    _CrtSetReportFile(_CRT_ASSERT, _CRTDBG_FILE_STDERR);
    _CrtSetReportMode(_CRT_ERROR, _CRTDBG_MODE_FILE);
    _CrtSetReportFile(_CRT_ERROR, _CRTDBG_FILE_STDERR);

    // Guarantees stack for the unhandled-exception filter to run on when the
    // fault itself is a stack overflow; only covers this thread (each
    // service's main thread, since Init runs there), which is the documented
    // extent of the fix.
    ULONG stackGuaranteeBytes = 32 * 1024;
    SetThreadStackGuarantee(&stackGuaranteeBytes);

    SetUnhandledExceptionFilter(&TopLevelExceptionFilter);
    _set_invalid_parameter_handler(&InvalidParameterHandler);
    std::signal(SIGABRT, &AbortSignalHandler);
}

} // namespace bahamut::debug
