#include "include.hxx"
#include <Offsets/OffsetLoader.hpp>
#include <Offsets/AutoUpdater.hpp>
#include <runtime_paths.hpp>
#include <lazyui/lazyui.hpp>
#include <ui/ui.hpp>
#include <features/config/config.h>
#include <features/lighting/skyshader/skyshader.h>
#include <features/highlight_chams/highlight_chams.h>
#include <features/license/license.h>
#include <features/license/license_ui.h>

#include <cstdio>
#include <cstring>
#include <cwchar>

static void log_loop_stall(const char* stage, double ms)
{
    if (ms < 200.0)
        return;

    const std::string path = runtime_paths::LogFilePath("stall.log");
    if (path.empty())
        return;

    FILE* file = nullptr;
    if (fopen_s(&file, path.c_str(), "a") != 0 || file == nullptr)
        return;

    SYSTEMTIME time{};
    GetLocalTime(&time);
    fprintf(file, "%02u:%02u:%02u.%03u  %-20s %9.1f ms\n",
        time.wHour, time.wMinute, time.wSecond, time.wMilliseconds, stage, ms);
    fclose(file);
}

static double elapsed_ms(const std::chrono::steady_clock::time_point& start)
{
    return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
}

static void reset_stall_log()
{
    const std::string path = runtime_paths::LogFilePath("stall.log");
    if (!path.empty())
        DeleteFileA(path.c_str());
}

static int fail_startup(const char* message)
{
    printf("%s\n", message);
    if (settings::menu::hide_console)
        MessageBoxA(nullptr, message, external_config::cheat_name.c_str(), MB_OK | MB_ICONERROR);
    return 1;
}

namespace
{
    struct RobloxWindowSearch
    {
        DWORD filter_pid = 0;   // 0 = any process
        DWORD found_pid = 0;
        bool found = false;
    };

    BOOL CALLBACK FindRobloxWindowProc(HWND hwnd, LPARAM lparam)
    {
        auto* search = reinterpret_cast<RobloxWindowSearch*>(lparam);
        DWORD window_pid = 0;
        GetWindowThreadProcessId(hwnd, &window_pid);
        if (!window_pid || !IsWindowVisible(hwnd))
            return TRUE;
        if (search->filter_pid != 0 && window_pid != search->filter_pid)
            return TRUE;

        // Ignore owned/tool windows; the game's main window is a visible,
        // unowned top-level window (class "WINDOWSCLIENT", title "Roblox").
        if (GetWindow(hwnd, GW_OWNER) != nullptr)
            return TRUE;
        if (GetWindowLongPtrW(hwnd, GWL_EXSTYLE) & WS_EX_TOOLWINDOW)
            return TRUE;

        wchar_t cls[64]{};
        wchar_t title[64]{};
        GetClassNameW(hwnd, cls, 64);
        GetWindowTextW(hwnd, title, 64);
        if (_wcsicmp(cls, L"WINDOWSCLIENT") == 0 || _wcsicmp(title, L"Roblox") == 0)
        {
            search->found = true;
            search->found_pid = window_pid;
            return FALSE;
        }
        return TRUE;
    }

    DWORD FindRobloxWindowPid()
    {
        RobloxWindowSearch search{};
        EnumWindows(FindRobloxWindowProc, reinterpret_cast<LPARAM>(&search));
        return search.found_pid;
    }

    bool RobloxHasVisibleWindow(DWORD pid)
    {
        RobloxWindowSearch search{};
        search.filter_pid = pid;
        EnumWindows(FindRobloxWindowProc, reinterpret_cast<LPARAM>(&search));
        return search.found;
    }

    bool IsCurrentProcessElevated()
    {
        HANDLE token = nullptr;
        if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token))
            return false;

        TOKEN_ELEVATION elevation{};
        DWORD size = sizeof(elevation);
        const BOOL ok = GetTokenInformation(token, TokenElevation, &elevation, sizeof(elevation), &size);
        CloseHandle(token);
        return ok && elevation.TokenIsElevated != 0;
    }

    // noir runs elevated, so spawning Roblox directly would hand it an
    // administrator token. Instead borrow the desktop shell's token so Roblox
    // starts with normal user rights, like the official shortcut does.
    bool LaunchWithExplorerToken(const std::wstring& exe_path, const std::wstring& work_dir)
    {
        HWND shell = GetShellWindow();
        if (!shell)
            shell = FindWindowW(L"Shell_TrayWnd", nullptr);
        if (!shell)
            return false;

        DWORD shell_pid = 0;
        GetWindowThreadProcessId(shell, &shell_pid);
        if (!shell_pid)
            return false;

        HANDLE shell_process = OpenProcess(PROCESS_QUERY_INFORMATION, FALSE, shell_pid);
        if (!shell_process)
            return false;

        HANDLE shell_token = nullptr;
        const BOOL opened = OpenProcessToken(shell_process, TOKEN_DUPLICATE | TOKEN_QUERY, &shell_token);
        CloseHandle(shell_process);
        if (!opened || !shell_token)
            return false;

        HANDLE primary_token = nullptr;
        const BOOL duplicated = DuplicateTokenEx(
            shell_token,
            TOKEN_ASSIGN_PRIMARY | TOKEN_DUPLICATE | TOKEN_QUERY | TOKEN_ADJUST_DEFAULT | TOKEN_ADJUST_SESSIONID,
            nullptr, SecurityImpersonation, TokenPrimary, &primary_token);
        CloseHandle(shell_token);
        if (!duplicated || !primary_token)
            return false;

        std::wstring command = L"\"" + exe_path + L"\"";
        std::vector<wchar_t> command_line(command.begin(), command.end());
        command_line.push_back(L'\0');

        STARTUPINFOW si{};
        si.cb = sizeof(si);
        PROCESS_INFORMATION pi{};
        const BOOL created = CreateProcessWithTokenW(
            primary_token, LOGON_WITH_PROFILE, exe_path.c_str(), command_line.data(),
            CREATE_UNICODE_ENVIRONMENT, nullptr, work_dir.c_str(), &si, &pi);
        CloseHandle(primary_token);
        if (!created)
            return false;

        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
        return true;
    }

    bool LaunchViaDesktopShell(const std::wstring& exe_path, const std::wstring& work_dir)
    {
        wchar_t system_dir[MAX_PATH]{};
        const UINT len = GetSystemDirectoryW(system_dir, MAX_PATH);
        if (len == 0 || len >= MAX_PATH)
            return false;

        // explorer.exe hands the target to the running desktop shell, which
        // starts it with the normal (non-elevated) user token.
        const std::wstring explorer = std::wstring(system_dir) + L"\\explorer.exe";
        const std::wstring command = L"\"" + explorer + L"\" \"" + exe_path + L"\"";
        std::vector<wchar_t> command_line(command.begin(), command.end());
        command_line.push_back(L'\0');

        STARTUPINFOW si{};
        si.cb = sizeof(si);
        PROCESS_INFORMATION pi{};
        if (!CreateProcessW(explorer.c_str(), command_line.data(), nullptr, nullptr, FALSE,
            0, nullptr, work_dir.c_str(), &si, &pi))
            return false;

        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
        return true;
    }

    std::filesystem::path FindRobloxPlayerExecutable()
    {
        wchar_t local_app_data[MAX_PATH]{};
        if (!GetEnvironmentVariableW(L"LOCALAPPDATA", local_app_data, MAX_PATH))
            return {};

        const auto versions_dir = std::filesystem::path(local_app_data) / L"Roblox" / L"Versions";
        std::error_code ec;
        std::filesystem::path best;
        std::filesystem::file_time_type best_time{};

        for (std::filesystem::directory_iterator it(
                 versions_dir, std::filesystem::directory_options::skip_permission_denied, ec), end;
             !ec && it != end; it.increment(ec))
        {
            std::error_code entry_ec;
            if (!it->is_directory(entry_ec))
                continue;

            const auto name = it->path().filename().wstring();
            if (name.rfind(L"version-", 0) != 0)
                continue;

            const auto candidate = it->path() / L"RobloxPlayerBeta.exe";
            if (!std::filesystem::is_regular_file(candidate, entry_ec))
                continue;

            const auto stamp = std::filesystem::last_write_time(candidate, entry_ec);
            if (entry_ec)
                continue;

            if (best.empty() || stamp > best_time)
            {
                best = candidate;
                best_time = stamp;
            }
        }
        return best;
    }

    bool LaunchRobloxPlayer()
    {
        const auto exe = FindRobloxPlayerExecutable();
        if (exe.empty())
        {
            // Fallback for installs registered through the Roblox protocol
            // (for example the Microsoft Store build).
            const auto result = ShellExecuteW(nullptr, L"open", L"roblox://", nullptr, nullptr, SW_SHOWNORMAL);
            return reinterpret_cast<INT_PTR>(result) > 32;
        }

        const std::wstring exe_path = exe.wstring();
        const std::wstring work_dir = exe.parent_path().wstring();

        if (!IsCurrentProcessElevated())
        {
            std::wstring command = L"\"" + exe_path + L"\"";
            std::vector<wchar_t> command_line(command.begin(), command.end());
            command_line.push_back(L'\0');

            STARTUPINFOW si{};
            si.cb = sizeof(si);
            PROCESS_INFORMATION pi{};
            if (CreateProcessW(exe_path.c_str(), command_line.data(), nullptr, nullptr, FALSE,
                0, nullptr, work_dir.c_str(), &si, &pi))
            {
                CloseHandle(pi.hThread);
                CloseHandle(pi.hProcess);
                return true;
            }
        }
        else
        {
            if (LaunchWithExplorerToken(exe_path, work_dir))
                return true;
            if (LaunchViaDesktopShell(exe_path, work_dir))
                return true;
        }

        const auto result = ShellExecuteW(nullptr, L"open", exe_path.c_str(), nullptr,
            work_dir.c_str(), SW_SHOWNORMAL);
        return reinterpret_cast<INT_PTR>(result) > 32;
    }

    bool RobloxProcessExited(HANDLE process)
    {
        if (!process || process == INVALID_HANDLE_VALUE)
            return true;
        DWORD exit_code = 0;
        return GetExitCodeProcess(process, &exit_code) && exit_code != STILL_ACTIVE;
    }

    [[noreturn]] void CloseNoirNow()
    {
        // Helper threads stay detached for the lifetime of the process, so
        // there is no clean join path. Terminate immediately once Roblox is gone.
        TerminateProcess(GetCurrentProcess(), 0);
        ExitProcess(0);
    }

    void MonitorRoblox(DWORD pid, HANDLE process)
    {
        constexpr auto kPollInterval = std::chrono::milliseconds(400);
        constexpr auto kWindowGoneGrace = std::chrono::milliseconds(1500);

        bool saw_window = false;
        bool window_missing = false;
        auto missing_since = std::chrono::steady_clock::time_point{};

        while (true)
        {
            if (RobloxProcessExited(process))
                CloseNoirNow();

            if (RobloxHasVisibleWindow(pid))
            {
                saw_window = true;
                window_missing = false;
            }
            else if (saw_window)
            {
                const auto now = std::chrono::steady_clock::now();
                if (!window_missing)
                {
                    window_missing = true;
                    missing_since = now;
                }
                else if (now - missing_since >= kWindowGoneGrace)
                {
                    // Roblox can keep RobloxPlayerBeta.exe alive in the tray
                    // after the app window is closed; treat a vanished main
                    // window as the app being closed.
                    CloseNoirNow();
                }
            }

            std::this_thread::sleep_for(kPollInterval);
        }
    }

    struct GameCoreSnapshot
    {
        std::uint64_t fake_datamodel = 0;
        std::uint64_t datamodel = 0;
        std::uint64_t players = 0;
        std::uint64_t workspace = 0;
        std::uint64_t local_player = 0;
        std::uint64_t local_character = 0;
        std::uint64_t visengine = 0;
        std::uint64_t camera = 0;
        std::uint64_t camera_subject = 0;
        std::uint64_t game_id = 0;
        std::uint64_t place_id = 0;
    };

    // Reads the live game core through the current offsets. Returns false if
    // any read fails (e.g. Roblox is mid-teleport or rebuilding instances).
    bool ReadGameCore(GameCoreSnapshot& out, bool update_globals)
    {
        GameCoreSnapshot core;
        try
        {
            const std::uint64_t module = memory->get_module_address();
            core.fake_datamodel = memory->read<std::uint64_t>(module + Offsets::FakeDataModel::Pointer);
            if (core.fake_datamodel)
                core.datamodel = memory->read<std::uint64_t>(core.fake_datamodel + Offsets::FakeDataModel::RealDataModel);

            if (core.datamodel)
            {
                rbx::instance_t dm(core.datamodel);
                core.players = dm.find_first_child_by_class("Players").address;
                core.workspace = dm.find_first_child_by_class("Workspace").address;
                core.game_id = memory->read<std::uint64_t>(core.datamodel + Offsets::DataModel::GameId);
                core.place_id = memory->read<std::uint64_t>(core.datamodel + Offsets::DataModel::PlaceId);
            }

            core.visengine = memory->read<std::uint64_t>(module + Offsets::VisualEngine::Pointer);

            if (core.players)
                core.local_player = memory->read<std::uint64_t>(core.players + Offsets::Player::LocalPlayer);
            if (core.local_player)
                core.local_character = memory->read<std::uint64_t>(core.local_player + Offsets::Player::ModelInstance);
            if (core.workspace)
                core.camera = memory->read<std::uint64_t>(core.workspace + Offsets::Workspace::CurrentCamera);
            if (core.camera)
                core.camera_subject = memory->read<std::uint64_t>(core.camera + Offsets::Camera::CameraSubject);
        }
        catch (...)
        {
            return false;
        }

        out = core;
        if (update_globals)
        {
            if (core.datamodel) game::datamodel = rbx::instance_t(core.datamodel);
            if (core.players) game::players = rbx::instance_t(core.players);
            if (core.workspace) game::workspace = rbx::instance_t(core.workspace);
            if (core.visengine) game::visengine = rbx::visualengine_t(core.visengine);
        }
        return true;
    }

    void RunOffsetValidation()
    {
        int total = 0, valid = 0;
        std::string fails;
#define VFAIL(name) do { fails += "  [FAIL] " name "\n"; } while(0)
#define VCHECK(name, val) do { total++; if ((val) != 0) valid++; else VFAIL(name); } while(0)
#define VREAD(name, base, off) [&]() -> std::uint64_t { total++; if ((base) == 0) { VFAIL(name); return 0; } try { auto v = memory->read<std::uint64_t>((base) + (off)); if (v != 0) { valid++; return v; } } catch (...) {} VFAIL(name); return 0; }()
#define VFLOAT(name, base, off, lo, hi) do { total++; try { float v = memory->read<float>((base) + (off)); if (v >= (lo) && v <= (hi)) valid++; else VFAIL(name); } catch (...) { VFAIL(name); } } while(0)

        auto find_child_by_class = [](std::uint64_t root, const char* cls) -> std::uint64_t {
            if (!root) return 0;
            try { return rbx::instance_t(root).find_first_child_by_class(cls).address; } catch (...) { return 0; }
        };

        GameCoreSnapshot core{};
        ReadGameCore(core, false);

        // Core
        VCHECK("FakeDataModel::Pointer", core.fake_datamodel);
        VCHECK("DataModel", core.datamodel);
        VCHECK("VisualEngine::Pointer", core.visengine);
        VCHECK("Players", core.players);

        // Services
        const std::uint64_t workspace = core.workspace ? core.workspace : find_child_by_class(core.datamodel, "Workspace");
        const std::uint64_t lighting = find_child_by_class(core.datamodel, "Lighting");
        VCHECK("Workspace", workspace);
        VCHECK("Lighting", lighting);
        VCHECK("TextChatService", find_child_by_class(core.datamodel, "TextChatService"));
        VCHECK("RunService", find_child_by_class(core.datamodel, "RunService"));
        VCHECK("UserInputService", find_child_by_class(core.datamodel, "UserInputService"));
        VCHECK("CoreGui", find_child_by_class(core.datamodel, "CoreGui"));

        // Workspace
        const std::uint64_t camera = VREAD("Workspace::CurrentCamera", workspace, Offsets::Workspace::CurrentCamera);
        const std::uint64_t world = VREAD("Workspace::World", workspace, Offsets::Workspace::World);

        // Camera
        if (camera) { VREAD("Camera::CameraSubject", camera, Offsets::Camera::CameraSubject); VFLOAT("Camera::FieldOfView", camera, Offsets::Camera::FieldOfView, 1.0f, 180.0f); }

        // Player
        std::uint64_t local_player = 0;
        if (core.players) { local_player = VREAD("Player::LocalPlayer", core.players, Offsets::Player::LocalPlayer); if (local_player) { VREAD("Player::ModelInstance", local_player, Offsets::Player::ModelInstance); } }

        // VisualEngine
        const std::uint64_t render_view = VREAD("VisualEngine::RenderView", core.visengine, Offsets::VisualEngine::RenderView);
        if (render_view) { VREAD("RenderView::VisualEngine", render_view, Offsets::RenderView::VisualEngine); VREAD("RenderView::DeviceD3D11", render_view, Offsets::RenderView::DeviceD3D11); }

        // World
        if (world) { VFLOAT("World::Gravity", world, Offsets::World::Gravity, 0.1f, 10000.0f); }

        // Lighting
        if (lighting) { VFLOAT("Lighting::Brightness", lighting, Offsets::Lighting::Brightness, 0.0f, 100.0f); VFLOAT("Lighting::ClockTime", lighting, Offsets::Lighting::ClockTime, -1.0f, 48.0f); }

        // DataModel props
        if (core.datamodel) { VREAD("DataModel::GameId", core.datamodel, Offsets::DataModel::GameId); VREAD("DataModel::PlaceId", core.datamodel, Offsets::DataModel::PlaceId); }

        // Instance structure
        if (core.players) {
            try { auto cs = memory->read<std::uint64_t>(core.players + Offsets::Instance::ChildrenStart); auto s = memory->read<std::uint64_t>(cs); auto e = memory->read<std::uint64_t>(cs + Offsets::Instance::ChildrenEnd); total++; if (s && e && e > s) valid++; else VFAIL("Instance::Children"); }
            catch (...) { total++; VFAIL("Instance::Children"); }
            try { auto nc = memory->read<std::uint64_t>(core.players + Offsets::Instance::NameContainer); auto n = nc ? memory->read_string(nc + Offsets::Instance::Name) : std::string(); total++; if (n == "Players") valid++; else VFAIL("Instance::Name"); }
            catch (...) { total++; VFAIL("Instance::Name"); }
            try { auto cd = memory->read<std::uint64_t>(core.players + Offsets::Instance::ClassDescriptor); auto cn = memory->read<std::uint64_t>(cd + Offsets::Instance::ClassName); auto c = memory->read_string(cn); total++; if (c == "Players") valid++; else VFAIL("Instance::ClassName"); }
            catch (...) { total++; VFAIL("Instance::ClassName"); }
        }

        // Humanoid
        if (local_player) { try { auto m = rbx::player_t(local_player).get_model_instance(); if (m.address) { auto h = rbx::instance_t(m.address).find_first_child("Humanoid"); if (h.address) { VFLOAT("Humanoid::Health", h.address, Offsets::Humanoid::Health, 0.0f, 1000000.0f); VFLOAT("Humanoid::MaxHealth", h.address, Offsets::Humanoid::MaxHealth, 0.1f, 1000000.0f); VFLOAT("Humanoid::Walkspeed", h.address, Offsets::Humanoid::Walkspeed, 0.0f, 10000.0f); VFLOAT("Humanoid::JumpPower", h.address, Offsets::Humanoid::JumpPower, 0.0f, 10000.0f); } } } catch (...) {} }

        // TaskScheduler
        try { auto ts = memory->read<std::uint64_t>(memory->get_module_address() + Offsets::TaskScheduler::Pointer); total++; if (ts) valid++; else VFAIL("TaskScheduler::Pointer"); }
        catch (...) { total++; VFAIL("TaskScheduler::Pointer"); }

#undef VFAIL
#undef VCHECK
#undef VREAD
#undef VFLOAT

        char summary[64];
        snprintf(summary, sizeof(summary), "=== %d/%d offsets valid ===\n", valid, total);
        std::lock_guard<std::mutex> lock(settings::globals::offset_validation_mutex);
        settings::globals::offset_validation_result = "\n=== Offset Validation ===\n" + fails + summary;
        printf("%s", settings::globals::offset_validation_result.c_str());
    }

    // Used when the cheat was started before joining a game: wait until the game
    // is actually loaded, then validate once and store the result for rescan to print.
    void DeferredOffsetValidation()
    {
        bool game_armed = false;
        std::chrono::steady_clock::time_point game_deadline{};
        bool core_armed = false;
        std::chrono::steady_clock::time_point camera_grace_deadline{};

        while (true)
        {
            const auto now = std::chrono::steady_clock::now();
            GameCoreSnapshot core{};
            const bool ok = ReadGameCore(core, false);
            const bool core_ready = ok && core.workspace && core.visengine && core.local_player &&
                core.local_character && core.camera;
            const bool game_joined = ok && core.datamodel && core.workspace && core.players &&
                core.game_id != 0 && core.place_id != 0;

            if (core_ready)
            {
                if (!core_armed)
                {
                    core_armed = true;
                    camera_grace_deadline = now + std::chrono::seconds(3);
                }
                if (core.camera_subject || now >= camera_grace_deadline)
                    break;
            }
            else
            {
                core_armed = false;
            }

            if (game_joined)
            {
                if (!game_armed)
                {
                    game_armed = true;
                    game_deadline = now + std::chrono::seconds(15);
                }
                // In a game but the core never became ready: this likely means
                // an offset is stale, so validate anyway and report the failures.
                if (!core_ready && now >= game_deadline)
                    break;
            }
            else
            {
                game_armed = false;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(500));
        }
        RunOffsetValidation();
    }
}

int main()
{
    std::this_thread::sleep_for(std::chrono::milliseconds(100));

    // Anchor any remaining relative paths to the exe folder, so shortcuts or
    // elevated launches don't change where data is read or written. Runtime
    // data itself lives under %LOCALAPPDATA%\noir (see runtime_paths.hpp).
    {
        wchar_t exe_path[MAX_PATH]{};
        if (GetModuleFileNameW(nullptr, exe_path, MAX_PATH))
        {
            wchar_t* slash = wcsrchr(exe_path, L'\\');
            if (slash)
            {
                *slash = L'\0';
                SetCurrentDirectoryW(exe_path);
            }
        }
    }

    // One-time migration of offsets/configs from older builds that stored them
    // next to the exe.
    runtime_paths::MigrateLegacyLayout();

    // Load external config (rebranding) first
    external_config::load();

    // Console visibility: external config sets the startup default, and the
    // Settings -> Menu -> Hide Console toggle controls it live.
    settings::menu::hide_console = external_config::hide_console;
    if (settings::menu::hide_console)
    {
        if (HWND console_window = GetConsoleWindow())
            ShowWindow(console_window, SW_HIDE);
    }
    std::thread(console::run).detach();

    printf("=== %s ===\n\n", external_config::cheat_name.c_str());

    // Overlay initialization is shared between the startup license gate (shown
    // only when validation does not succeed immediately) and the normal flow.
    bool overlay_initialized = false;
    auto initialize_overlay = [&]() -> const char* {
        if (overlay_initialized)
            return nullptr;

        if (!render->create_window())
            return "failed to create window";
        if (!render->create_device())
            return "failed to create device";
        if (!render->create_imgui())
            return "failed to create imgui";

        lazyui::app = { render->detail->window, render->detail->device,
            render->detail->device_context, render->detail->swap_chain };
        if (!ui::load_fonts())
            printf("failed to load lazyui fonts\n");

        overlay_initialized = true;
        return nullptr;
    };

    // Serial-key license gate, fail-closed. Startup only continues after the
    // license server explicitly validates the key for this machine's HWID.
    // The saved key is only used as auto-fill and is revalidated every startup.
    const std::string hwid = license::GetHwid();
    if (hwid.empty())
        return fail_startup("Gagal membaca HWID perangkat. Lisensi tidak dapat divalidasi.");

    const std::string saved_key = license::LoadSavedKey();
    std::string initial_license_error;
    std::string initial_license_code;
    bool license_ok = false;

    if (!saved_key.empty())
    {
        printf("Memvalidasi lisensi...\n");
        license::ValidationResult result = license::ValidateKey(saved_key, hwid);
        if (result.success)
        {
            license::SetSession(result);
            license_ok = true;
            printf("Lisensi valid: %s\n", result.key.c_str());
        }
        else
        {
            initial_license_error = result.message;
            initial_license_code = result.code;
            printf("Validasi lisensi gagal (%s): %s\n", result.code.c_str(), result.message.c_str());
        }
    }

    if (!license_ok)
    {
        if (const char* overlay_error = initialize_overlay())
            return fail_startup(overlay_error);

        render->set_license_gate_mode(true);
        license_ui::GateResult gate = license_ui::RunStartupGate(
            saved_key, hwid, initial_license_error, initial_license_code);
        render->set_license_gate_mode(false);

        if (gate.outcome != license_ui::GateOutcome::Validated)
        {
            render->hide_overlay();
            const std::string reason = gate.validation.message.empty()
                ? std::string("Lisensi tidak valid. Aplikasi ditutup.")
                : gate.validation.message;
            return fail_startup(reason.c_str());
        }

        license::SaveSavedKey(gate.validation.key);
        license::SetSession(gate.validation);
        render->hide_overlay();
        printf("Lisensi valid: %s\n", gate.validation.key.c_str());
    }

    static const char* BINARY_NAME = ("RobloxPlayerBeta.exe");

    printf("Waiting for Roblox...\n");

    // Roblox is "open" only when it has a visible main window. A tray-only
    // RobloxPlayerBeta.exe left in the background after closing the app is
    // still detected by process scan, but the app itself is not open.
    DWORD roblox_pid = FindRobloxWindowPid();
    if (roblox_pid == 0)
    {
        // Give an already-starting Roblox a moment to show its window before
        // launching another instance.
        for (int i = 0; i < 4 && roblox_pid == 0; ++i)
        {
            std::this_thread::sleep_for(std::chrono::milliseconds(400));
            roblox_pid = FindRobloxWindowPid();
        }
    }
    if (roblox_pid == 0)
    {
        printf("Roblox not detected, launching Roblox...\n");
        if (LaunchRobloxPlayer())
        {
            printf("Launched Roblox, waiting for its window...\n");
        }
        else
        {
            printf("WARNING: failed to launch Roblox automatically\n");
            if (settings::menu::hide_console)
                MessageBoxA(nullptr,
                    "Could not launch Roblox automatically. Please open Roblox manually.",
                    external_config::cheat_name.c_str(), MB_OK | MB_ICONWARNING);
        }
    }

    while (roblox_pid == 0)
    {
        std::this_thread::sleep_for(std::chrono::milliseconds(500));
        roblox_pid = FindRobloxWindowPid();
    }
    printf("Roblox found!\n");

    while (!memory->attach_to_process_by_pid(roblox_pid))
    {
        std::this_thread::sleep_for(std::chrono::milliseconds(500));
        const DWORD visible_pid = FindRobloxWindowPid();
        if (visible_pid != 0)
            roblox_pid = visible_pid;
    }
    printf("Attached to Roblox!\n");

    // Close noir as soon as Roblox exits or its main window disappears.
    std::thread(MonitorRoblox, roblox_pid, memory->get_process_handle()).detach();

    while (!memory->find_module_address(BINARY_NAME))
    {
        std::this_thread::sleep_for(std::chrono::milliseconds(500));
    }
    printf("Module found!\n");

    // Auto-update offsets (manifest -> compare version -> download -> cache).
    // One check on startup; if anything fails the last good cache is kept.
    AutoUpdater::UpdateResult updateResult = AutoUpdater::CheckForUpdates();
    if (!updateResult.message.empty()) {
        printf("AutoUpdater: %s\n", updateResult.message.c_str());
    }

    // Load offsets from the (possibly refreshed) JSON (creates offsets.json if missing)
    int offsetResult = OffsetLoader::LoadOffsets();
    if (offsetResult == -1) {
        printf("WARNING: offsets.json has errors, using built-in defaults\n");
    }

    // Check Roblox version
    std::string robloxVersion = OffsetLoader::GetRobloxVersionFromProcess(memory->get_process_handle(), memory->get_process_id());

    bool version_mismatch = false;

    const std::string offsetsFilePath = OffsetLoader::DefaultOffsetsPath().string();

    if (OffsetLoader::WasLoadedFromJson()) {
        std::string expectedVersion = OffsetLoader::GetExpectedVersion();
        if (!robloxVersion.empty() && !expectedVersion.empty() && robloxVersion != expectedVersion) {
            version_mismatch = true;
            printf("\n");
            printf("========================================\n");
            printf("  WARNING: Roblox version mismatch!\n");
            printf("========================================\n");
            printf("  Offsets version: %s\n", expectedVersion.c_str());
            printf("  Roblox version:  %s\n", robloxVersion.c_str());
            printf("\n");
            printf("  Your offsets are OUTDATED.\n");
            printf("\n");
            printf("  HOW TO UPDATE:\n");
            printf("  1. Find a website that provides Roblox\n");
            printf("     offsets in JSON format\n");
            printf("  2. Save/replace offsets.json at:\n");
            printf("     %s\n", offsetsFilePath.c_str());
            printf("  3. Restart the cheat\n");
            printf("========================================\n");
            printf("\n");
            printf("Continuing automatically with the current offsets...\n");
            if (!settings::menu::hide_console)
                std::this_thread::sleep_for(std::chrono::seconds(2));
        }
    }
    else {
        if (!robloxVersion.empty() && robloxVersion != Offsets::ClientVersion) {
            version_mismatch = true;
            printf("\n");
            printf("========================================\n");
            printf("  WARNING: Built-in offsets are outdated!\n");
            printf("========================================\n");
            printf("  Built-in version: %s\n", Offsets::ClientVersion.c_str());
            printf("  Roblox version:   %s\n", robloxVersion.c_str());
            printf("\n");
            printf("  HOW TO FIX:\n");
            printf("  1. Find a website that provides Roblox\n");
            printf("     offsets in JSON format\n");
            printf("  2. Save the file as offsets.json at:\n");
            printf("     %s\n", offsetsFilePath.c_str());
            printf("  3. Restart the cheat\n");
            printf("========================================\n");
            printf("\n");
            printf("Continuing automatically with the built-in offsets...\n");
            if (!settings::menu::hide_console)
                std::this_thread::sleep_for(std::chrono::seconds(2));
        }
    }

    // Wait for the DataModel and core services, then validate offsets once the
    // game is actually loaded. Roblox creates DataModel/Players on the loading
    // screen long before VisualEngine, the local character and the camera
    // exist; validating offsets at that point gives false failures.
    printf("Waiting for game to load...\n");
    GameCoreSnapshot core{};
    bool validate_on_startup = false;
    bool base_ready = false;
    bool armed = false;
    auto wait_deadline = std::chrono::steady_clock::now() + std::chrono::seconds(30);
    auto camera_grace_deadline = std::chrono::steady_clock::time_point{};

    while (true)
    {
        const bool ok = ReadGameCore(core, true);
        if (ok)
        {
            base_ready = core.datamodel && core.players && core.workspace && core.visengine;
            const bool core_ready = base_ready && core.local_player && core.local_character && core.camera;
            const bool in_menu = core.game_id == 0 && core.place_id == 0;

            if (core_ready)
            {
                if (!armed)
                {
                    armed = true;
                    camera_grace_deadline = std::chrono::steady_clock::now() + std::chrono::seconds(3);
                }
                if (core.camera_subject || std::chrono::steady_clock::now() >= camera_grace_deadline)
                {
                    validate_on_startup = true;
                    break;
                }
            }
            else
            {
                armed = false;
                // Sitting in the menu: don't block startup, validation will run
                // from the background thread as soon as a game is joined.
                if (in_menu && core.players && core.workspace && core.visengine)
                    break;
            }
        }
        if (std::chrono::steady_clock::now() >= wait_deadline)
            break;
        std::this_thread::sleep_for(std::chrono::milliseconds(250));
    }

    if (core.local_player) game::local_player = { core.local_player };
    if (core.local_character) game::local_character = { core.local_character };
    if (core.camera) game::camera = core.camera;
    printf("Game loaded!\n");

    if (validate_on_startup || !base_ready)
    {
        RunOffsetValidation();
    }
    else
    {
        printf("Game not joined yet - offsets will be validated once you join a game.\n");
        std::thread(DeferredOffsetValidation).detach();
    }

    std::thread(cache::run).detach();
    std::this_thread::sleep_for(std::chrono::milliseconds(25));

    if (!InitializeStorage())
        return fail_startup("failed to initialize storage");

    std::thread(AutoRescanHandler).detach();
    std::thread(aimbot::run).detach();
    std::thread(silentaim::run).detach();
    std::thread(triggerbot::run_aimbot).detach();
    std::thread(triggerbot::run_silentaim).detach();
    std::thread(rage::hitsounds_detector_thread).detach();
    std::thread(rage::hittracers_detector_thread).detach();
    std::thread(rage::orbit::run).detach();
    std::thread(rage::rapidfire::run).detach();
    std::thread(rage::hitbox_expander::run).detach();
    std::thread(rage::spin360::run).detach();
    rage::desync::initialize();
    std::thread(rage::magicbullet::run).detach();
    std::thread(rage::noclip::run).detach();
    std::thread(rage::hipheight::run).detach();
    std::thread(rage::autokill::run).detach();
    std::thread(rage::infiniteshot::run).detach();
    std::thread(movement::run).detach();
    std::thread(movement::gravity::run).detach();
    std::thread(lighting::fog::run).detach();
    std::thread(lighting::exposure::run).detach();
    std::thread(lighting::clocktime::run).detach();
    std::thread(lighting::shadows::run).detach();
    std::thread(lighting::skybox::run).detach();
    std::thread(lighting::ambient::run).detach();
    std::thread(Cheat::Features::SkyShader::Run).detach();
    std::thread(highlight_chams::Run).detach();
    // freecam runs in its own high-priority thread
    static std::atomic<bool> freecam_stop{ false };
    std::thread([]() { movement::freecam::thread_main(freecam_stop); }).detach();
    std::thread(exploits::headless::run).detach();
    std::thread(exploits::korblox::run).detach();
    std::thread(exploits::antiafk::run).detach();
    std::thread(exploits::fpscaps::run).detach();
    std::thread(exploits::freezeplayer::run).detach();
    std::thread(exploits::animchanger::run).detach();
    std::thread([]() {
        while (true) {
            features::skinchanger::tick();
            std::this_thread::sleep_for(std::chrono::milliseconds(200));
        }
        }).detach();
    std::this_thread::sleep_for(std::chrono::milliseconds(25));

    // Autoload config if set
    if (!external_config::autoload_config.empty())
    {
        if (config::config_exists(external_config::autoload_config))
        {
            config::load_config(external_config::autoload_config);
            printf("Autoloaded config: %s\n", external_config::autoload_config.c_str());
        }
        else
        {
            printf("Autoload config '%s' not found, using defaults\n", external_config::autoload_config.c_str());
        }
    }

    if (!overlay_initialized)
    {
        if (const char* overlay_error = initialize_overlay())
            return fail_startup(overlay_error);
    }
    else
    {
        render->show_overlay_passive();
    }

    reset_stall_log();

    while (true)
    {
        const auto loop_start = std::chrono::steady_clock::now();
        auto stage_start = loop_start;

        render->start_render();
        log_loop_stall("start_render", elapsed_ms(stage_start));

        if (!should_render_ui())
        {
            stage_start = std::chrono::steady_clock::now();
            render->end_render();
            log_loop_stall("end_render_skip", elapsed_ms(stage_start));
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
            continue;
        }

        stage_start = std::chrono::steady_clock::now();
        render->render_visuals();
        log_loop_stall("render_visuals", elapsed_ms(stage_start));

        if (render->running)
        {
            stage_start = std::chrono::steady_clock::now();
            render->render_menu();
            log_loop_stall("render_menu", elapsed_ms(stage_start));
        }

        stage_start = std::chrono::steady_clock::now();
        render->end_render();
        log_loop_stall("end_render", elapsed_ms(stage_start));

        log_loop_stall("frame_total", elapsed_ms(loop_start));

        if (settings::menu::performance_mode)
        {
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
    }

    return 0;
}