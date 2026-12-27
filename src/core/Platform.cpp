#include "Platform.hpp"

#include <cstdlib>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <shellapi.h>
#include <objbase.h>
#include <shlobj.h>
#include <shobjidl.h>
#endif

namespace fs = std::filesystem;

namespace Platform
{

std::string ToUtf8(const fs::path& path)
{
    const std::u8string u8 = path.u8string();
    return std::string(u8.begin(), u8.end());
}

fs::path FromUtf8(const std::string& utf8)
{
    return fs::path(std::u8string(utf8.begin(), utf8.end()));
}

#ifdef _WIN32

static std::wstring Widen(const std::string& utf8)
{
    if (utf8.empty()) return {};
    const int n = MultiByteToWideChar(CP_UTF8, 0, utf8.data(), (int)utf8.size(), nullptr, 0);
    std::wstring out(n, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, utf8.data(), (int)utf8.size(), out.data(), n);
    return out;
}

static std::string LastErrorText()
{
    const DWORD code = GetLastError();
    wchar_t* buf = nullptr;
    FormatMessageW(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS,
                   nullptr, code, 0, reinterpret_cast<wchar_t*>(&buf), 0, nullptr);
    std::string text = "erro " + std::to_string(code);
    if (buf) {
        const int n = WideCharToMultiByte(CP_UTF8, 0, buf, -1, nullptr, 0, nullptr, nullptr);
        std::string msg(n > 0 ? n - 1 : 0, '\0');
        WideCharToMultiByte(CP_UTF8, 0, buf, -1, msg.data(), n, nullptr, nullptr);
        while (!msg.empty() && (msg.back() == '\n' || msg.back() == '\r')) msg.pop_back();
        text += ": " + msg;
        LocalFree(buf);
    }
    return text;
}

bool OpenWithDefaultApp(const fs::path& path, std::string* error)
{
    // ShellExecute returns a value > 32 on success.
    const auto rc = reinterpret_cast<INT_PTR>(
        ShellExecuteW(nullptr, L"open", path.wstring().c_str(), nullptr, nullptr, SW_SHOWNORMAL));
    if (rc > 32) return true;
    if (error) *error = "Nenhum programa associado a " + ToUtf8(path.extension());
    return false;
}

bool RevealInFileManager(const fs::path& path, std::string* error)
{
    std::wstring args = L"/select,\"" + path.lexically_normal().make_preferred().wstring() + L"\"";
    const auto rc = reinterpret_cast<INT_PTR>(
        ShellExecuteW(nullptr, L"open", L"explorer.exe", args.c_str(), nullptr, SW_SHOWNORMAL));
    if (rc > 32) return true;
    if (error) *error = "Explorer não abriu";
    return false;
}

bool RunDetached(const std::string& commandLineUtf8, std::string* error)
{
    // /s with the whole line in quotes: cmd strips exactly the outer pair, so the
    // quotes inside the command (paths with spaces) survive.
    std::wstring line = L"cmd.exe /d /s /c \"" + Widen(commandLineUtf8) + L"\"";

    STARTUPINFOW si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    // CREATE_NO_WINDOW gives cmd a hidden console that console children inherit;
    // DETACHED_PROCESS would make each of them pop a console window of its own.
    if (!CreateProcessW(nullptr, line.data(), nullptr, nullptr, FALSE,
                        CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) {
        if (error) *error = LastErrorText();
        return false;
    }
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return true;
}

bool IsOnPath(const std::string& program)
{
    const std::wstring name = Widen(program);
    for (const wchar_t* ext : { L".exe", L".cmd", L".bat" }) {
        wchar_t found[MAX_PATH];
        if (SearchPathW(nullptr, name.c_str(), ext, MAX_PATH, found, nullptr) > 0)
            return true;
    }
    return false;
}

static fs::path ShellFolder(int csidl)
{
    wchar_t buf[MAX_PATH];
    if (SUCCEEDED(SHGetFolderPathW(nullptr, csidl, nullptr, SHGFP_TYPE_CURRENT, buf)))
        return fs::path(buf);
    return {};
}

fs::path UserDataDir()
{
    fs::path base = ShellFolder(CSIDL_APPDATA);
    if (base.empty()) base = fs::temp_directory_path();
    const fs::path dir = base / "FractalEngine";
    std::error_code ec;
    fs::create_directories(dir, ec);
    return dir;
}

fs::path DocumentsDir()
{
    fs::path docs = ShellFolder(CSIDL_PERSONAL);
    if (docs.empty()) {
        if (const char* home = std::getenv("USERPROFILE")) docs = fs::path(home) / "Documents";
    }
    return docs;
}

bool HasNativeDialogs() { return true; }

namespace {

enum class DialogKind { Folder, Open, Save };

struct DialogRequest
{
    DialogKind   Kind;
    std::wstring Title;
    fs::path     InitialDir;
    std::wstring DefaultName;
    std::wstring FilterName;
    std::wstring Pattern;
    std::wstring DefaultExt;
};

fs::path RunFileDialog(const DialogRequest& req)
{
    // O GLFW não inicializa COM nesta thread. Se já estiver inicializado em outro
    // modo, CoInitializeEx falha mas o diálogo ainda funciona.
    const HRESULT init = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);

    fs::path result;
    IFileDialog* dlg = nullptr;
    const bool save = req.Kind == DialogKind::Save;
    HRESULT hr = CoCreateInstance(save ? CLSID_FileSaveDialog : CLSID_FileOpenDialog, nullptr,
                                  CLSCTX_INPROC_SERVER,
                                  save ? IID_IFileSaveDialog : IID_IFileOpenDialog,
                                  reinterpret_cast<void**>(&dlg));
    if (SUCCEEDED(hr)) {
        DWORD opts = 0;
        dlg->GetOptions(&opts);
        opts |= FOS_FORCEFILESYSTEM | FOS_NOCHANGEDIR;
        if (req.Kind == DialogKind::Folder) opts |= FOS_PICKFOLDERS;
        if (req.Kind == DialogKind::Open)   opts |= FOS_FILEMUSTEXIST;
        if (save)                           opts |= FOS_OVERWRITEPROMPT;
        dlg->SetOptions(opts);
        dlg->SetTitle(req.Title.c_str());

        if (!req.Pattern.empty()) {
            const COMDLG_FILTERSPEC spec[] = { { req.FilterName.c_str(), req.Pattern.c_str() },
                                               { L"Todos os arquivos", L"*.*" } };
            dlg->SetFileTypes(2, spec);
        }
        if (!req.DefaultExt.empty())  dlg->SetDefaultExtension(req.DefaultExt.c_str());
        if (!req.DefaultName.empty()) dlg->SetFileName(req.DefaultName.c_str());

        std::error_code ec;
        if (!req.InitialDir.empty() && fs::is_directory(req.InitialDir, ec)) {
            IShellItem* folder = nullptr;
            const std::wstring dir = fs::absolute(req.InitialDir, ec).make_preferred().wstring();
            if (SUCCEEDED(SHCreateItemFromParsingName(dir.c_str(), nullptr, IID_IShellItem,
                                                      reinterpret_cast<void**>(&folder)))) {
                dlg->SetFolder(folder);
                folder->Release();
            }
        }

        // GetActiveWindow é a janela do GLFW: o diálogo fica modal em cima dela
        if (SUCCEEDED(dlg->Show(GetActiveWindow()))) {
            IShellItem* item = nullptr;
            if (SUCCEEDED(dlg->GetResult(&item))) {
                PWSTR path = nullptr;
                if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &path))) {
                    result = fs::path(path);
                    CoTaskMemFree(path);
                }
                item->Release();
            }
        }
        dlg->Release();
    }

    if (SUCCEEDED(init)) CoUninitialize();
    return result;
}

} // namespace

fs::path PickFolder(const std::string& title, const fs::path& initialDir)
{
    return RunFileDialog({ DialogKind::Folder, Widen(title), initialDir, {}, {}, {}, {} });
}

fs::path PickOpenFile(const std::string& title, const fs::path& initialDir,
                      const std::string& filterName, const std::string& pattern)
{
    return RunFileDialog({ DialogKind::Open, Widen(title), initialDir, {},
                           Widen(filterName), Widen(pattern), {} });
}

fs::path PickSaveFile(const std::string& title, const fs::path& initialDir,
                      const std::string& defaultName, const std::string& filterName,
                      const std::string& pattern, const std::string& defaultExt)
{
    return RunFileDialog({ DialogKind::Save, Widen(title), initialDir, Widen(defaultName),
                           Widen(filterName), Widen(pattern), Widen(defaultExt) });
}

std::vector<std::string> CommandLineArgs(int, char**)
{
    std::vector<std::string> out;
    int n = 0;
    LPWSTR* wargv = CommandLineToArgvW(GetCommandLineW(), &n);
    if (!wargv) return out;
    for (int i = 1; i < n; ++i)
        out.push_back(ToUtf8(fs::path(wargv[i])));
    LocalFree(wargv);
    return out;
}

#else  // POSIX

static std::string ShellQuote(const std::string& s)
{
    std::string out = "'";
    for (char c : s) out += (c == '\'') ? std::string("'\\''") : std::string(1, c);
    return out + "'";
}

static bool RunSystem(const std::string& cmd, std::string* error)
{
    if (std::system((cmd + " >/dev/null 2>&1 &").c_str()) == 0) return true;
    if (error) *error = "falha ao executar: " + cmd;
    return false;
}

bool OpenWithDefaultApp(const fs::path& path, std::string* error)
{
#ifdef __APPLE__
    return RunSystem("open " + ShellQuote(ToUtf8(path)), error);
#else
    return RunSystem("xdg-open " + ShellQuote(ToUtf8(path)), error);
#endif
}

bool RevealInFileManager(const fs::path& path, std::string* error)
{
#ifdef __APPLE__
    return RunSystem("open -R " + ShellQuote(ToUtf8(path)), error);
#else
    return RunSystem("xdg-open " + ShellQuote(ToUtf8(path.parent_path())), error);
#endif
}

bool RunDetached(const std::string& commandLineUtf8, std::string* error)
{
    return RunSystem(commandLineUtf8, error);
}

bool IsOnPath(const std::string& program)
{
    return std::system(("command -v " + ShellQuote(program) + " >/dev/null 2>&1").c_str()) == 0;
}

fs::path UserDataDir()
{
    fs::path base;
    if (const char* xdg = std::getenv("XDG_CONFIG_HOME")) base = xdg;
    else if (const char* home = std::getenv("HOME"))      base = fs::path(home) / ".config";
    else                                                  base = fs::temp_directory_path();
    const fs::path dir = base / "fractal-engine";
    std::error_code ec;
    fs::create_directories(dir, ec);
    return dir;
}

fs::path DocumentsDir()
{
    const char* home = std::getenv("HOME");
    return home ? fs::path(home) / "Documents" : fs::path();
}

// Sem diálogo nativo aqui: as telas caem no campo de texto
bool HasNativeDialogs() { return false; }

fs::path PickFolder(const std::string&, const fs::path&) { return {}; }

fs::path PickOpenFile(const std::string&, const fs::path&, const std::string&, const std::string&) { return {}; }

fs::path PickSaveFile(const std::string&, const fs::path&, const std::string&, const std::string&,
                      const std::string&, const std::string&) { return {}; }

std::vector<std::string> CommandLineArgs(int argc, char** argv)
{
    return std::vector<std::string>(argv + (argc > 0 ? 1 : 0), argv + argc);
}

#endif

} // namespace Platform
