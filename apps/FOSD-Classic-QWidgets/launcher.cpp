#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <cstdlib>
#include <string>

namespace {
int startupError(const wchar_t *operation, DWORD error,
                 const std::wstring &path = std::wstring()) {
    std::wstring message = operation;
    if (!path.empty())
        message += L"\n" + path;
    message += L"\nWindows error: " + std::to_wstring(error);
    MessageBoxW(nullptr, message.c_str(), L"FOSD startup", MB_OK | MB_ICONERROR);
    return EXIT_FAILURE;
}
} // namespace

int WINAPI WinMain(HINSTANCE, HINSTANCE, LPSTR, int) {
    wchar_t executable[32768];
    const DWORD capacity = ARRAYSIZE(executable);
    const DWORD length = GetModuleFileNameW(nullptr, executable, capacity);
    if (!length || length >= capacity)
        return startupError(L"Unable to locate the FOSD executable.", GetLastError());

    const std::wstring path(executable, length);
    const std::wstring libraries = path.substr(0, path.find_last_of(L"\\/")) + L"\\lib";
    // Keep the process identity and installation root unchanged. Excluding the
    // executable and working directories also ignores DLLs left by old installs.
    constexpr DWORD search = LOAD_LIBRARY_SEARCH_SYSTEM32 | LOAD_LIBRARY_SEARCH_USER_DIRS;
    if (!SetDefaultDllDirectories(search))
        return startupError(L"Unable to configure the FOSD library search path.", GetLastError());
    if (!AddDllDirectory(libraries.c_str()))
        return startupError(L"Unable to open the FOSD library directory.", GetLastError(), libraries);

    const std::wstring runtime = libraries + L"\\FOSD-Classic-Application.dll";
    HMODULE module = LoadLibraryExW(runtime.c_str(), nullptr, search | LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR);
    if (!module)
        return startupError(L"Unable to load the FOSD application or one of its dependencies.", GetLastError(), runtime);

    using Entry = int (*)(int, char **);
    const auto run = reinterpret_cast<Entry>(GetProcAddress(module, "FosdRunApplication"));
    if (!run)
        return startupError(L"Unable to find the FOSD application entry point.", GetLastError(), runtime);

    // Qt and VTK may keep process-wide objects; leave the DLL loaded until exit.
    return run(__argc, __argv);
}
