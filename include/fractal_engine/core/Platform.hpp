/**
 * @file Platform.hpp
 * @brief OS helpers: launching external programs, revealing files, UTF-8 path conversion.
 *
 * ImGui and the rest of the editor work in UTF-8, while @c std::filesystem::path::string()
 * on Windows returns the ANSI code page. Use @ref Platform::ToUtf8 / @ref Platform::FromUtf8
 * whenever a path crosses that boundary.
 */
#pragma once
#include <filesystem>
#include <string>
#include <vector>

namespace Platform
{
    /// UTF-8 text of @p path (forward slashes are kept as they are).
    std::string ToUtf8(const std::filesystem::path& path);

    /// Builds a path from UTF-8 text.
    std::filesystem::path FromUtf8(const std::string& utf8);

    /// Opens @p path with the program the OS associates with its extension.
    bool OpenWithDefaultApp(const std::filesystem::path& path, std::string* error = nullptr);

    /// Opens the system file manager with @p path selected.
    bool RevealInFileManager(const std::filesystem::path& path, std::string* error = nullptr);

    /**
     * @brief Runs a shell command line without waiting for it and without a console window.
     *
     * On Windows the line goes through @c cmd.exe, so PATH lookup, @c .cmd shims such as
     * VS Code's @c code and @c %VAR% expansion all work.
     */
    bool RunDetached(const std::string& commandLineUtf8, std::string* error = nullptr);

    /// @return @c true if @p program (e.g. "code") resolves through PATH.
    bool IsOnPath(const std::string& program);

    /// Per-user folder for engine data (recent projects, preferences, window layout):
    /// %APPDATA%/FractalEngine on Windows, ~/.config/fractal-engine elsewhere. Created on demand.
    std::filesystem::path UserDataDir();

    /// The user's Documents folder (follows OneDrive redirection on Windows).
    std::filesystem::path DocumentsDir();

    /// @return @c true where the Pick* functions below show a real dialog (Windows).
    bool HasNativeDialogs();

    /// Native folder picker. Blocks until closed; returns an empty path if cancelled.
    std::filesystem::path PickFolder(const std::string& title, const std::filesystem::path& initialDir = {});

    /**
     * @brief Native "open file" dialog. Blocks until closed; empty path if cancelled.
     * @param filterName  Label of the file type, e.g. "Cenas".
     * @param pattern     Matching pattern, e.g. "*.json".
     */
    std::filesystem::path PickOpenFile(const std::string& title, const std::filesystem::path& initialDir,
                                       const std::string& filterName, const std::string& pattern);

    /// Native "save as" dialog; asks before overwriting. @p defaultExt has no dot ("json").
    std::filesystem::path PickSaveFile(const std::string& title, const std::filesystem::path& initialDir,
                                       const std::string& defaultName, const std::string& filterName,
                                       const std::string& pattern, const std::string& defaultExt);

    /// Program arguments in UTF-8, without the program itself. On Windows they are read from
    /// the wide command line, because @p argv uses the ANSI code page.
    std::vector<std::string> CommandLineArgs(int argc, char** argv);
}
