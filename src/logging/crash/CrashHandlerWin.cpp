#include "CrashHandlerWin.h"
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QStandardPaths>
#include <QTemporaryFile>

#ifdef Q_OS_WIN
#include <windows.h>
#include <DbgHelp.h>
#include <atomic>
#include <cstdlib>
#include <cwchar>
#include <exception>
#include <process.h>
#endif

namespace fosd::logging {
#ifdef Q_OS_WIN
namespace {
wchar_t g_dir[MAX_PATH];
wchar_t g_markerPath[MAX_PATH];
wchar_t g_ver[64];
bool g_full = false;
HMODULE g_dbg = nullptr;
decltype(&MiniDumpWriteDump) g_dump = nullptr;
CrashHandlerWin::FlushCallback g_flush = nullptr;

LPTOP_LEVEL_EXCEPTION_FILTER previousFilter = nullptr;
_invalid_parameter_handler previousInvalid = nullptr;
_purecall_handler previousPure = nullptr;
std::terminate_handler previousTerminate = nullptr;

// DbgHelp is single-threaded. Only one fault may use the static buffers and DLL at a time.
enum class FilterState { Disabled, Ready, Writing };
std::atomic<FilterState> state{FilterState::Disabled};
static_assert(decltype(state)::is_always_lock_free);

void writeSummary(const wchar_t *path, const char *bytes, DWORD length) {
    HANDLE file =
        CreateFileW(path, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE)
        return;
    DWORD written = 0;
    WriteFile(file, bytes, length, &written, nullptr);
    FlushFileBuffers(file);
    CloseHandle(file);
}

LONG WINAPI writeCrash(EXCEPTION_POINTERS *exception) {
    FilterState expected = FilterState::Ready;
    if (!state.compare_exchange_strong(expected, FilterState::Writing))
        return EXCEPTION_CONTINUE_SEARCH;

    SYSTEMTIME utc{};
    GetSystemTime(&utc);
    const DWORD pid = GetCurrentProcessId();
    const DWORD tid = GetCurrentThreadId();
    wchar_t base[MAX_PATH];
    wchar_t dumpPath[2 * MAX_PATH];
    wchar_t textPath[2 * MAX_PATH];
    swprintf_s(base, _countof(base), L"FOSD-%ls-%04u%02u%02u-%02u%02u%02u-pid%lu-tid%lu", g_ver,
               utc.wYear, utc.wMonth, utc.wDay, utc.wHour, utc.wMinute, utc.wSecond, pid, tid);
    swprintf_s(dumpPath, _countof(dumpPath), L"%ls\\%ls.dmp", g_dir, base);
    swprintf_s(textPath, _countof(textPath), L"%ls\\%ls.crash.txt", g_dir, base);

    HANDLE dump = CreateFileW(dumpPath, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                              FILE_ATTRIBUTE_NORMAL, nullptr);
    if (dump != INVALID_HANDLE_VALUE) {
        MINIDUMP_EXCEPTION_INFORMATION info{tid, exception, FALSE};
        const auto flags =
            g_full ? MiniDumpWithFullMemory
                   : static_cast<MINIDUMP_TYPE>(MiniDumpWithIndirectlyReferencedMemory |
                                                MiniDumpWithThreadInfo |
                                                MiniDumpWithUnloadedModules | MiniDumpScanMemory);
        const BOOL ok = g_dump(GetCurrentProcess(), pid, dump, flags, &info, nullptr, nullptr);
        FlushFileBuffers(dump);
        CloseHandle(dump);
        if (!ok)
            DeleteFileW(dumpPath);
    }

    const auto *record = exception ? exception->ExceptionRecord : nullptr;
    wchar_t summary[512];
    const int length =
        swprintf_s(summary, _countof(summary),
                   L"exception=0x%08lX\r\nversion=%ls\r\ndump=%ls.dmp\r\naddress=0x%p\r\n"
                   L"utc=%04u-%02u-%02uT%02u:%02u:%02uZ\r\n",
                   record ? record->ExceptionCode : 0UL, g_ver, base,
                   record ? record->ExceptionAddress : nullptr, utc.wYear, utc.wMonth, utc.wDay,
                   utc.wHour, utc.wMinute, utc.wSecond);
    if (length > 0) {
        char bytes[sizeof(summary) * 2];
        const int size = WideCharToMultiByte(CP_UTF8, 0, summary, length, bytes, sizeof(bytes),
                                             nullptr, nullptr);
        if (size > 0) {
            writeSummary(textPath, bytes, static_cast<DWORD>(size));
            writeSummary(g_markerPath, bytes, static_cast<DWORD>(size));
        }
    }
    if (g_flush)
        g_flush();
    state.store(FilterState::Ready);
    return EXCEPTION_EXECUTE_HANDLER;
}

[[noreturn]] void terminateHook() {
    CONTEXT context{};
    RtlCaptureContext(&context);
    EXCEPTION_RECORD record{};
    record.ExceptionCode = 0xE0000001;
    record.ExceptionFlags = EXCEPTION_NONCONTINUABLE;
#ifdef _M_X64
    record.ExceptionAddress = reinterpret_cast<void *>(context.Rip);
#endif
    EXCEPTION_POINTERS pointers{&record, &context};
    writeCrash(&pointers);
    _exit(3);
}

void invalidHook(const wchar_t *, const wchar_t *, const wchar_t *, unsigned, uintptr_t) {
    terminateHook();
}

bool writableDirectory(const QString &path) {
    if (!QDir().mkpath(path))
        return false;
    QTemporaryFile probe(QDir(path).filePath(QStringLiteral(".fosd-XXXXXX")));
    return probe.open();
}

void pruneDumps(const QDir &dir, int limit) {
    const auto files = dir.entryInfoList({QStringLiteral("*.dmp")}, QDir::Files | QDir::NoSymLinks,
                                         QDir::Time | QDir::Reversed);
    auto remaining = files.size();
    for (const auto &file : files) {
        if (remaining <= limit)
            break;
        if (QFile::remove(file.absoluteFilePath())) {
            QFile::remove(dir.filePath(file.completeBaseName() + QStringLiteral(".crash.txt")));
            --remaining;
        }
    }
}
} // namespace
#endif

CrashHandlerWin::~CrashHandlerWin() {
    shutdown();
}

bool CrashHandlerWin::initialize(const QString &version, const LoggingSettings &settings,
                                 FlushCallback flush) {
    shutdown();
    m_directory = qEnvironmentVariable("FOSD_CRASH_DUMP_DIR");
    if (m_directory.isEmpty())
        m_directory = QDir(QCoreApplication::applicationDirPath()).filePath("CrashDumps");

#ifdef Q_OS_WIN
    m_directory = QDir(m_directory).absolutePath();
    if (!writableDirectory(m_directory)) {
        const auto data = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation);
        if (data.isEmpty())
            return false;
        m_directory = QDir(data).filePath(QStringLiteral("FOSD/CrashDumps"));
        if (!writableDirectory(m_directory))
            return false;
    }
    pruneDumps(QDir(m_directory), qMax(1, settings.maxCrashDumps));

    m_directory = QDir::toNativeSeparators(m_directory);
    constexpr wchar_t markerSuffix[] = L"\\last_crash.marker";
    if (m_directory.size() + _countof(markerSuffix) > _countof(g_markerPath))
        return false;
    wcscpy_s(g_dir, _countof(g_dir), qUtf16Printable(m_directory));
    swprintf_s(g_markerPath, _countof(g_markerPath), L"%ls%ls", g_dir, markerSuffix);
    const auto label = version.isEmpty() ? QStringLiteral("unknown") : version;
    wcsncpy_s(g_ver, _countof(g_ver), qUtf16Printable(label), _TRUNCATE);

    g_dbg = LoadLibraryW(L"DbgHelp.dll");
    if (!g_dbg)
        return false;
    g_dump = reinterpret_cast<decltype(g_dump)>(GetProcAddress(g_dbg, "MiniDumpWriteDump"));
    if (!g_dump) {
        FreeLibrary(g_dbg);
        g_dbg = nullptr;
        return false;
    }

    g_full = qEnvironmentVariable("FOSD_FULL_DUMP") == QStringLiteral("1");
    g_flush = flush;
    ULONG stackSize = 32 * 1024;
    SetThreadStackGuarantee(&stackSize);
    state.store(FilterState::Ready);
    previousFilter = SetUnhandledExceptionFilter(writeCrash);
    previousInvalid = _set_invalid_parameter_handler(invalidHook);
    previousPure = _set_purecall_handler(terminateHook);
    previousTerminate = std::set_terminate(terminateHook);
    m_installed = true;
#else
    Q_UNUSED(version)
    Q_UNUSED(settings)
    Q_UNUSED(flush)
#endif
    return true;
}

void CrashHandlerWin::shutdown() {
#ifdef Q_OS_WIN
    if (!m_installed)
        return;
    SetUnhandledExceptionFilter(previousFilter);
    _set_invalid_parameter_handler(previousInvalid);
    _set_purecall_handler(previousPure);
    std::set_terminate(previousTerminate);

    // Do not unload the DLL while a concurrent fault is still writing a dump.
    FilterState expected = FilterState::Ready;
    while (!state.compare_exchange_strong(expected, FilterState::Disabled)) {
        expected = FilterState::Ready;
        Sleep(1);
    }
    if (g_dbg)
        FreeLibrary(g_dbg);
    g_dbg = nullptr;
    g_dump = nullptr;
    g_flush = nullptr;
    m_installed = false;
#endif
}
} // namespace fosd::logging
