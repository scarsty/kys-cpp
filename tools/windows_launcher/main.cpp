#include <Windows.h>
#include <CommCtrl.h>

#include "../../mlcc/INIReader.h"

#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <string_view>

namespace
{

int showWindowsError(const std::wstring& message, DWORD error)
{
    wchar_t details[2048]{};
    FormatMessageW(FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS,
        nullptr, error, 0, details, static_cast<DWORD>(std::size(details)), nullptr);
    const auto text = message + L"\n\n" + details + L"\nWindows 錯誤碼：" + std::to_wstring(error);
    MessageBoxW(nullptr, text.c_str(), L"金群自走棋", MB_OK | MB_ICONERROR);
    return 1;
}

constexpr char preferenceSection[] = "game";
constexpr char preferenceKey[] = "renderer";
constexpr wchar_t preferenceVariable[] = L"KYS_RENDERER_PREFERENCE";

struct RendererChoice
{
    const wchar_t* renderer{};
    bool remember{};
};

DWORD loadPreferences(const std::filesystem::path& preferences, INIReaderNormal& configuration)
{
    if (std::ifstream input(preferences, std::ios::binary); input)
    {
        const std::string content{std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>()};
        configuration.loadString(content);
        return ERROR_SUCCESS;
    }
    std::error_code error;
    if (std::filesystem::exists(preferences, error) || error)
        return error ? error.value() : ERROR_READ_FAULT;
    return ERROR_SUCCESS;
}

DWORD savePreferences(const std::filesystem::path& preferences, const INIReaderNormal& configuration)
{
    auto temporary = preferences;
    temporary += L"." + std::to_wstring(GetCurrentProcessId()) + L".tmp";
    const auto content = configuration.toString();
    std::ofstream output(temporary, std::ios::binary | std::ios::trunc);
    output.write(content.data(), static_cast<std::streamsize>(content.size()));
    output.close();
    if (!output)
    {
        DeleteFileW(temporary.c_str());
        return ERROR_WRITE_FAULT;
    }
    if (MoveFileExW(temporary.c_str(), preferences.c_str(), MOVEFILE_REPLACE_EXISTING)) return ERROR_SUCCESS;
    const auto error = GetLastError();
    DeleteFileW(temporary.c_str());
    return error;
}

RendererChoice chooseRenderer(std::wstring_view previous)
{
    const bool chinese = PRIMARYLANGID(GetUserDefaultUILanguage()) == LANG_CHINESE;
    constexpr int openGL = 100;
    constexpr int direct3d = 101;
    const TASKDIALOG_BUTTON buttons[] = {{openGL, L"OpenGL"}, {direct3d, L"Direct3D 12"}};
    TASKDIALOGCONFIG dialog{};
    dialog.cbSize = sizeof(dialog);
    dialog.dwCommonButtons = TDCBF_CANCEL_BUTTON;
    dialog.pszWindowTitle = chinese ? L"金群自走棋" : L"Heroes Drift";
    dialog.pszMainInstruction = chinese ? L"選擇圖形渲染器" : L"Choose a graphics renderer";
    dialog.pszContent = chinese ? L"如果不確定，請選擇 OpenGL。" : L"Choose OpenGL if you're unsure.";
    dialog.pszVerificationText = chinese ? L"記住選擇，不再詢問" : L"Remember my choice and stop asking";
    dialog.cButtons = static_cast<UINT>(std::size(buttons));
    dialog.pButtons = buttons;
    dialog.nDefaultButton = previous == L"direct3d12" ? direct3d : openGL;

    int button{};
    BOOL remember{};
    if (FAILED(TaskDialogIndirect(&dialog, &button, nullptr, &remember)))
        return {previous == L"direct3d12" ? L"direct3d12" : L"opengl", !previous.empty()};
    if (button == openGL) return {L"opengl", remember != FALSE};
    if (button == direct3d) return {L"direct3d12", remember != FALSE};
    return {};
}

}

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR arguments, int)
{
    std::wstring modulePath(256, L'\0');
    for (;;)
    {
        const auto length = GetModuleFileNameW(nullptr, modulePath.data(), static_cast<DWORD>(modulePath.size()));
        if (length == 0)
        {
            return showWindowsError(L"無法取得啟動程式的位置。", GetLastError());
        }
        if (length < modulePath.size())
        {
            modulePath.resize(length);
            break;
        }
        modulePath.resize(modulePath.size() * 2);
    }

    const auto packageDirectory = std::filesystem::path(modulePath).parent_path();
    const auto gameExecutable = packageDirectory / L"bin" / L"kys.exe";
    const auto preferences = packageDirectory / L"game" / L"config" / L"kysmod.ini";
    INIReaderNormal configuration;
    if (const auto error = loadPreferences(preferences, configuration); error != ERROR_SUCCESS)
        return showWindowsError(L"無法讀取遊戲設定。", error);
    const auto saved = configuration.getString(preferenceSection, preferenceKey);
    const wchar_t* previous = nullptr;
    if (_stricmp(saved.c_str(), "opengl") == 0) previous = L"opengl";
    if (_stricmp(saved.c_str(), "direct3d12") == 0) previous = L"direct3d12";
    std::wstring_view options(arguments);
    const auto firstOption = options.find_first_not_of(L" \t");
    const auto lastOption = options.find_last_not_of(L" \t");
    const bool rechoose = firstOption != std::wstring_view::npos
        && options.substr(firstOption, lastOption - firstOption + 1) == L"--choose-renderer";
    const bool prompt = !previous || rechoose;
    const auto choice = prompt ? chooseRenderer(previous ? previous : L"") : RendererChoice{previous, true};
    if (!choice.renderer) return 0;
    if (!SetEnvironmentVariableW(preferenceVariable, choice.renderer))
        return showWindowsError(L"無法設定渲染器。", GetLastError());

    if (prompt && (choice.remember || previous))
    {
        INIReaderNormal latest;
        if (const auto error = loadPreferences(preferences, latest); error != ERROR_SUCCESS)
            return showWindowsError(L"無法讀取遊戲設定。", error);
        const auto* renderer = std::wstring_view(choice.renderer) == L"direct3d12" ? "direct3d12" : "opengl";
        latest.setKey(preferenceSection, preferenceKey, choice.remember ? renderer : "0");
        if (const auto error = savePreferences(preferences, latest); error != ERROR_SUCCESS)
            return showWindowsError(L"無法儲存渲染器偏好。", error);
    }

    auto commandLine = L"\"" + gameExecutable.native() + L"\" game";
    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    PROCESS_INFORMATION process{};
    if (!CreateProcessW(gameExecutable.c_str(), commandLine.data(), nullptr, nullptr, FALSE,
            CREATE_NO_WINDOW, nullptr, packageDirectory.c_str(), &startup, &process))
    {
        const auto error = GetLastError();
        return showWindowsError(
            L"無法啟動遊戲。請先完整解壓縮遊戲資料夾。\n\n遊戲程式：" + gameExecutable.native(),
            error);
    }

    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
    return 0;
}
