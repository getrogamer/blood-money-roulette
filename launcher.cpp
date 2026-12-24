#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
#define WIN32_LEAN_AND_MEAN
#define _WIN32_WINNT 0x0601
#include <windows.h>
#include <tlhelp32.h>
#include <shellapi.h>
#include <commdlg.h>
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <stdexcept>
#include <string>
#include <vector>

namespace fs = std::filesystem;
namespace {
constexpr wchar_t kTitle[] = L"Hitman Blood Money Roulette";
constexpr wchar_t kGameExe[] = L"HitmanBloodMoney.exe";
constexpr wchar_t kModDll[] = L"HitmanRoulette.dll";
constexpr DWORD kWaitMs = 30000;

struct Handle {
    HANDLE value = nullptr;
    Handle() = default;
    explicit Handle(HANDLE h) : value(h) {}
    ~Handle() { if (valid()) CloseHandle(value); }
    Handle(const Handle&) = delete;
    Handle& operator=(const Handle&) = delete;
    Handle(Handle&& other) noexcept : value(other.value) { other.value = nullptr; }
    Handle& operator=(Handle&& other) noexcept {
        if (this != &other) { if (valid()) CloseHandle(value); value = other.value; other.value = nullptr; }
        return *this;
    }
    bool valid() const { return value && value != INVALID_HANDLE_VALUE; }
};

struct Failure { std::wstring message; };
[[noreturn]] void Fail(const std::wstring& message) { throw Failure{message}; }

std::wstring WindowsError(DWORD error) {
    wchar_t* raw = nullptr;
    FormatMessageW(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM |
                   FORMAT_MESSAGE_IGNORE_INSERTS, nullptr, error, 0,
                   reinterpret_cast<wchar_t*>(&raw), 0, nullptr);
    std::wstring text = raw ? raw : L"Unknown Windows error";
    if (raw) LocalFree(raw);
    while (!text.empty() && (text.back() == L'\r' || text.back() == L'\n' || text.back() == L' ')) text.pop_back();
    return text + L" (" + std::to_wstring(error) + L")";
}

[[noreturn]] void WinFail(const std::wstring& context, DWORD error = GetLastError()) {
    Fail(context + L"\n\n" + WindowsError(error));
}

bool EqualI(const std::wstring& a, const std::wstring& b) {
    return CompareStringOrdinal(a.c_str(), static_cast<int>(a.size()), b.c_str(),
                                static_cast<int>(b.size()), TRUE) == CSTR_EQUAL;
}

fs::path Canonical(const fs::path& path) {
    std::error_code ec;
    fs::path result = fs::canonical(path, ec);
    if (ec) Fail(L"Cannot find or access:\n" + path.wstring());
    return result;
}

fs::path OwnPath() {
    std::vector<wchar_t> buffer(32768);
    DWORD len = GetModuleFileNameW(nullptr, buffer.data(), static_cast<DWORD>(buffer.size()));
    if (!len || len >= buffer.size()) WinFail(L"Could not locate the roulette launcher.");
    return Canonical(fs::path(std::wstring(buffer.data(), len)));
}

bool IsExactProcess(HANDLE process, const fs::path& expected) {
    std::vector<wchar_t> buffer(32768);
    DWORD length = static_cast<DWORD>(buffer.size());
    if (!QueryFullProcessImageNameW(process, 0, buffer.data(), &length)) return false;
    std::error_code ec;
    const fs::path actual = fs::canonical(fs::path(std::wstring(buffer.data(), length)), ec);
    return !ec && EqualI(actual.wstring(), expected.wstring());
}

DWORD FindGame(const fs::path& expected) {
    Handle snapshot(CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0));
    if (!snapshot.valid()) WinFail(L"Could not inspect running games.");
    PROCESSENTRY32W entry{};
    entry.dwSize = sizeof(entry);
    if (!Process32FirstW(snapshot.value, &entry)) WinFail(L"Could not read the process list.");
    do {
        if (!EqualI(entry.szExeFile, expected.filename().wstring())) continue;
        Handle process(OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, entry.th32ProcessID));
        if (process.valid() && IsExactProcess(process.value, expected)) return entry.th32ProcessID;
    } while (Process32NextW(snapshot.value, &entry));
    return 0;
}

std::vector<MODULEENTRY32W> Modules(DWORD pid) {
    Handle snapshot;
    for (int attempt = 0; attempt < 10; ++attempt) {
        snapshot = Handle(CreateToolhelp32Snapshot(TH32CS_SNAPMODULE | TH32CS_SNAPMODULE32, pid));
        if (snapshot.valid()) break;
        if (GetLastError() != ERROR_BAD_LENGTH) WinFail(L"Could not inspect the game's loaded modules.");
        Sleep(50);
    }
    if (!snapshot.valid()) WinFail(L"The game's module list did not become available.");
    std::vector<MODULEENTRY32W> result;
    MODULEENTRY32W entry{};
    entry.dwSize = sizeof(entry);
    if (!Module32FirstW(snapshot.value, &entry)) WinFail(L"Could not read the game's loaded modules.");
    do { result.push_back(entry); } while (Module32NextW(snapshot.value, &entry));
    return result;
}

bool AlreadyLoaded(DWORD pid, const fs::path& modPath) {
    for (const auto& mod : Modules(pid)) {
        if (!EqualI(mod.szModule, kModDll)) continue;
        std::error_code ec;
        fs::path loaded = fs::canonical(fs::path(mod.szExePath), ec);
        if (!ec && EqualI(loaded.wstring(), modPath.wstring())) return true;
        Fail(L"A different copy of HitmanRoulette.dll is already loaded.\n\n"
             L"Close the game before switching roulette mod versions.");
    }
    return false;
}

void RequireX86(const fs::path& path) {
    Handle file(CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE |
                           FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr));
    if (!file.valid()) WinFail(L"Could not open:\n" + path.wstring());
    IMAGE_DOS_HEADER dos{};
    DWORD read = 0;
    if (!ReadFile(file.value, &dos, sizeof(dos), &read, nullptr) || read != sizeof(dos) ||
        dos.e_magic != IMAGE_DOS_SIGNATURE || dos.e_lfanew <= 0 || dos.e_lfanew > 16 * 1024 * 1024)
        Fail(L"This is not a valid Windows program:\n" + path.wstring());
    LARGE_INTEGER offset{};
    offset.QuadPart = dos.e_lfanew;
    if (!SetFilePointerEx(file.value, offset, nullptr, FILE_BEGIN)) WinFail(L"Could not read the program header.");
    DWORD signature = 0;
    IMAGE_FILE_HEADER header{};
    if (!ReadFile(file.value, &signature, sizeof(signature), &read, nullptr) || read != sizeof(signature) ||
        signature != IMAGE_NT_SIGNATURE || !ReadFile(file.value, &header, sizeof(header), &read, nullptr) ||
        read != sizeof(header) || header.Machine != IMAGE_FILE_MACHINE_I386)
        Fail(L"Roulette requires the 32-bit Windows game and mod:\n" + path.wstring());
}

DWORD StartGame(const fs::path& gamePath) {
    // Use Steam's own Blood Money shortcut. The protocol handler can exit
    // before the game starts, so its PID is never the game PID.
    SHELLEXECUTEINFOW launch{};
    launch.cbSize = sizeof(launch);
    launch.fMask = SEE_MASK_NOASYNC | SEE_MASK_FLAG_NO_UI;
    launch.lpVerb = L"open";
    launch.lpFile = L"steam://rungameid/6860";
    launch.nShow = SW_SHOWNORMAL;
    if (!ShellExecuteExW(&launch))
        WinFail(L"Windows could not open the Steam shortcut. Start Hitman: Blood Money "
                L"from your Steam Library, then run Roulette again with the game open.");

    // Allow time for Steam sign-in, cloud sync and launch options.
    const ULONGLONG deadline = GetTickCount64() + 120000;
    do {
        if (DWORD pid = FindGame(gamePath)) return pid;
        Sleep(250);
    } while (GetTickCount64() < deadline);
    Fail(L"Steam did not start the selected game within two minutes:\n" + gamePath.wstring() +
         L"\n\nCheck Steam for a prompt. Start Blood Money from your Library and run "
         L"Roulette again while the game is open. If the path above is wrong, "
         L"remove roulette-launcher.ini beside this launcher and select the installed game.");
}

Handle OpenGame(DWORD pid, const fs::path& expected) {
    constexpr DWORD rights = PROCESS_CREATE_THREAD | PROCESS_QUERY_INFORMATION |
                             PROCESS_VM_OPERATION | PROCESS_VM_WRITE | PROCESS_VM_READ | SYNCHRONIZE;
    Handle process(OpenProcess(rights, FALSE, pid));
    if (!process.valid()) WinFail(L"Could not access the game. If the game was started as administrator, "
                                  L"close it and start it normally using this launcher.");
    if (!IsExactProcess(process.value, expected)) Fail(L"The selected process is not the requested game executable.");
    return process;
}

void WaitUntilUnpacked(HANDLE process) {
    // Steam executable is packed on disk. Only touch the game after its known
    // SceneLoad prologue exists in memory; the DLL performs its own checks too.
    constexpr uintptr_t address = 0x004668C0;
    constexpr std::array<unsigned char, 10> expected = {0x56,0x8B,0x74,0x24,0x08,0x8B,0xC6,0x57,0xC6,0x01};
    const ULONGLONG deadline = GetTickCount64() + kWaitMs;
    do {
        if (WaitForSingleObject(process, 0) == WAIT_OBJECT_0)
            Fail(L"The game closed before roulette could load. Start Steam, then try again.");
        std::array<unsigned char, expected.size()> bytes{};
        SIZE_T received = 0;
        if (ReadProcessMemory(process, reinterpret_cast<LPCVOID>(address), bytes.data(), bytes.size(), &received) &&
            received == bytes.size() && bytes == expected) {
            Sleep(250);
            return;
        }
        Sleep(100);
    } while (GetTickCount64() < deadline);
    Fail(L"The supported game code did not appear within 30 seconds.\n\n"
         L"This roulette build requires the supported 32-bit Steam version of Hitman: Blood Money. "
         L"The game was left running without injection.");
}

LPTHREAD_START_ROUTINE RemoteLoadLibrary(DWORD pid) {
    HMODULE kernel = GetModuleHandleW(L"kernel32.dll");
    FARPROC load = kernel ? GetProcAddress(kernel, "LoadLibraryW") : nullptr;
    if (!load) WinFail(L"Could not locate the Windows DLL loader.");
    HMODULE owner = nullptr;
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                           reinterpret_cast<LPCWSTR>(load), &owner))
        WinFail(L"Could not identify the Windows DLL loader module.");
    std::vector<wchar_t> buffer(32768);
    DWORD length = GetModuleFileNameW(owner, buffer.data(), static_cast<DWORD>(buffer.size()));
    if (!length || length >= buffer.size()) WinFail(L"Could not locate the Windows DLL loader module.");
    const std::wstring name = fs::path(std::wstring(buffer.data(), length)).filename().wstring();
    const uintptr_t offset = reinterpret_cast<uintptr_t>(load) - reinterpret_cast<uintptr_t>(owner);
    for (const auto& module : Modules(pid)) {
        if (EqualI(module.szModule, name) && offset < module.modBaseSize)
            return reinterpret_cast<LPTHREAD_START_ROUTINE>(reinterpret_cast<uintptr_t>(module.modBaseAddr) + offset);
    }
    Fail(L"The Windows DLL loader module was not found in the game.");
}

void Inject(HANDLE process, DWORD pid, const fs::path& dll) {
    const LPTHREAD_START_ROUTINE loader = RemoteLoadLibrary(pid);
    const std::wstring path = dll.wstring();
    const SIZE_T bytes = (path.size() + 1) * sizeof(wchar_t);
    void* remote = VirtualAllocEx(process, nullptr, bytes, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
    if (!remote) WinFail(L"Could not allocate the DLL path in the game.");
    SIZE_T written = 0;
    if (!WriteProcessMemory(process, remote, path.c_str(), bytes, &written) || written != bytes) {
        DWORD error = GetLastError();
        VirtualFreeEx(process, remote, 0, MEM_RELEASE);
        WinFail(L"Could not pass the DLL path to the game.", error);
    }
    Handle thread(CreateRemoteThread(process, nullptr, 0, loader, remote, 0, nullptr));
    if (!thread.valid()) {
        DWORD error = GetLastError();
        VirtualFreeEx(process, remote, 0, MEM_RELEASE);
        WinFail(L"Could not load roulette into the game.", error);
    }
    DWORD wait = WaitForSingleObject(thread.value, kWaitMs);
    if (wait != WAIT_OBJECT_0) {
        // Keep the tiny path allocation valid if the loading thread is still
        // running. Never terminate a thread inside the Windows loader.
        if (wait == WAIT_TIMEOUT) Fail(L"Loading roulette took longer than 30 seconds.\n\n"
                                      L"Check the game's roulette panel or the adjacent log file. "
                                      L"Close the game before trying again if no panel appears.");
        WinFail(L"Could not wait for roulette to finish loading.");
    }
    DWORD result = 0;
    BOOL gotResult = GetExitCodeThread(thread.value, &result);
    DWORD error = GetLastError();
    VirtualFreeEx(process, remote, 0, MEM_RELEASE);
    if (!gotResult) WinFail(L"Could not verify the roulette loader result.", error);
    if (!result) Fail(L"Windows could not load HitmanRoulette.dll.\n\n"
                      L"Keep the DLL beside this launcher and check that Windows has not blocked it.");
    if (!AlreadyLoaded(pid, dll)) Fail(L"Windows reported success, but the roulette DLL was not found in the game.");
}
} // namespace

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) {
    try {
        int argc = 0;
        wchar_t** argv = CommandLineToArgvW(GetCommandLineW(), &argc);
        if (!argv) WinFail(L"Could not read launcher options.");
        bool silent = false;
        bool suppliedPath = false;
        bool help = false;
        fs::path gameFolder;
        std::wstring argumentError;
        for (int i = 1; i < argc; ++i) {
            std::wstring arg = argv[i];
            if (arg == L"--silent") silent = true;
            else if (arg == L"--help" || arg == L"-h" || arg == L"/?") help = true;
            else if (arg == L"--game" && i + 1 < argc && !suppliedPath) {
                gameFolder = argv[++i]; suppliedPath = true;
            } else if (!arg.empty() && arg.front() != L'-' && !suppliedPath) {
                gameFolder = arg; suppliedPath = true;
            } else argumentError = L"Unrecognized or repeated option: " + arg;
        }
        LocalFree(argv);
        if (!argumentError.empty()) Fail(argumentError + L"\n\nUse --help for usage.");
        if (help) {
            MessageBoxW(nullptr, L"HitmanRouletteLauncher.exe [game folder or executable] [--silent]\n\n"
                        L"--game PATH is also accepted. On first launch, select HitmanBloodMoney.exe.\n"
                        L"The selected location is remembered beside the launcher.\n\n"
                        L"The launcher starts Blood Money through Steam or uses the selected game "
                        L"if it is already running, then loads the adjacent "
                        L"HitmanRoulette.dll. --silent suppresses the success message.",
                        kTitle, MB_OK | MB_ICONINFORMATION);
            return 0;
        }
        const fs::path launcherDirectory = OwnPath().parent_path();
        const fs::path settings = launcherDirectory / L"roulette-launcher.ini";
        const fs::path dll = Canonical(launcherDirectory / kModDll);
        std::error_code ec;
        if (!suppliedPath) {
            std::vector<wchar_t> selected(32768);
            GetPrivateProfileStringW(L"Game", L"Path", L"", selected.data(),
                                     static_cast<DWORD>(selected.size()), settings.c_str());
            gameFolder = selected.data();
            if (gameFolder.empty() || !fs::is_regular_file(gameFolder, ec)) {
                const auto besideLauncher = launcherDirectory / kGameExe;
                if (fs::is_regular_file(besideLauncher, ec)) gameFolder = besideLauncher;
                else {
                    selected[0] = L'\0';
                    OPENFILENAMEW dialog{};
                    dialog.lStructSize = sizeof(dialog);
                    dialog.lpstrFilter = L"Blood Money executable (HitmanBloodMoney.exe)\0HitmanBloodMoney.exe\0\0";
                    dialog.lpstrFile = selected.data();
                    dialog.nMaxFile = static_cast<DWORD>(selected.size());
                    dialog.lpstrTitle = L"Select HitmanBloodMoney.exe in your Steam game folder";
                    dialog.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR | OFN_EXPLORER;
                    if (!GetOpenFileNameW(&dialog)) {
                        const DWORD error = CommDlgExtendedError();
                        if (error) Fail(L"Could not open the game picker (" + std::to_wstring(error) + L").");
                        return 0;
                    }
                    gameFolder = selected.data();
                }
            }
        }
        if (fs::is_directory(gameFolder, ec)) gameFolder /= kGameExe;
        const fs::path game = Canonical(gameFolder);
        if (!EqualI(game.filename().wstring(), kGameExe)) Fail(L"Choose HitmanBloodMoney.exe or its game folder.");
        RequireX86(game);
        RequireX86(dll);
        if (!WritePrivateProfileStringW(L"Game", L"Path", game.c_str(), settings.c_str()) && !silent)
            MessageBoxW(nullptr, L"The game can launch, but its location could not be saved.\n"
                        L"Extract this package to a folder you can write to, such as Documents.",
                        kTitle, MB_OK | MB_ICONINFORMATION);

        // A per-user mutex prevents two launcher windows from loading the same
        // mod concurrently between the module check and remote LoadLibrary.
        Handle mutex(CreateMutexW(nullptr, FALSE, L"Local\\HitmanBloodMoneyRouletteLauncher"));
        if (!mutex.valid()) WinFail(L"Could not prepare the roulette launcher.");
        DWORD lock = WaitForSingleObject(mutex.value, 0);
        if (lock != WAIT_OBJECT_0 && lock != WAIT_ABANDONED)
            Fail(L"Another roulette launcher is already working. Wait for it to finish.");

        DWORD pid = FindGame(game);
        const bool wasRunning = pid != 0;
        if (!pid) pid = StartGame(game);
        Handle process = OpenGame(pid, game);
        // A loaded mod may already have replaced the SceneLoad prologue with
        // its hook. Check existing games before waiting for original bytes.
        if (!(wasRunning && AlreadyLoaded(pid, dll))) {
            WaitUntilUnpacked(process.value);
            if (!AlreadyLoaded(pid, dll)) Inject(process.value, pid, dll);
        }
        ReleaseMutex(mutex.value);
        if (!silent) MessageBoxW(nullptr, L"Roulette is loaded in Hitman: Blood Money.\n\n"
                                  L"Look for the roulette panel in the game.", kTitle, MB_OK | MB_ICONINFORMATION);
        return 0;
    } catch (const Failure& error) {
        MessageBoxW(nullptr, error.message.c_str(), kTitle, MB_OK | MB_ICONERROR);
        return 1;
    } catch (const std::exception&) {
        MessageBoxW(nullptr, L"The launcher encountered an unexpected file or memory error.", kTitle, MB_OK | MB_ICONERROR);
        return 2;
    }
}
