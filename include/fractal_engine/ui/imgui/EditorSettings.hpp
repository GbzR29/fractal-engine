/**
 * @file EditorSettings.hpp
 * @brief User preferences of the editor (external code editor, etc.), stored as JSON
 *        in @c editor_settings.json inside @ref Platform::UserDataDir().
 */
#pragma once
#include <filesystem>
#include <string>

/// Programs the "open externally" action knows how to launch.
enum class ExternalEditorKind : int
{
    VSCode = 0,
    Cursor,
    NotepadPlusPlus,
    SublimeText,
    SystemDefault,   ///< Whatever Windows associates with the file extension.
    Custom,          ///< @ref EditorSettings::CustomCommand.
    COUNT
};

const char* ExternalEditorLabel(ExternalEditorKind kind);

struct EditorSettings
{
    ExternalEditorKind ExternalEditor = ExternalEditorKind::VSCode;

    /// Command line for @ref ExternalEditorKind::Custom.
    /// Placeholders: {file}, {line}, {project} (the open project's folder).
    std::string CustomCommand = "\"C:/Program Files/MyEditor/editor.exe\" \"{file}\"";

    /// When on, double-clicking a script and the Script component's Edit button
    /// open the external editor instead of the built-in one.
    bool PreferExternalEditor = false;

    bool Load(const std::filesystem::path& file);
    bool Save(const std::filesystem::path& file) const;

    /// editor_settings.json in the per-user data folder.
    static std::filesystem::path DefaultPath();
};

/**
 * @brief Opens @p file in the editor chosen in @p settings, at @p line (1-based; 0 = top).
 * @param error  Receives a human-readable reason on failure.
 */
bool OpenInExternalEditor(const EditorSettings& settings,
                          const std::filesystem::path& file, int line,
                          std::string* error = nullptr);
