/**
 * @file ScriptEditorPanel.hpp
 * @brief Built-in code editor ("Script Editor" window): tabs, syntax highlighting,
 *        save/reload, and error markers from Lua messages.
 *
 * Wraps ImGuiColorTextEdit (include/third_party/ImGuiColorTextEdit). Files edited
 * elsewhere (e.g. in VS Code) are picked up automatically: a clean tab reloads in
 * place, a tab with unsaved edits asks which version to keep.
 */
#pragma once
#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <vector>

class ScriptEditorPanel
{
public:
    ScriptEditorPanel();
    ~ScriptEditorPanel();

    /**
     * @brief Opens @p path in a tab, or switches to it if it is already open.
     * @param path  Absolute, or relative to the assets root.
     * @param line  1-based line to put the cursor on; 0 keeps the current position.
     * @return @c false if the file could not be read.
     */
    bool Open(const std::filesystem::path& path, int line = 0);

    /// Draws the window. @p open is the visibility flag the window's close button clears.
    void Draw(bool* open);

    /// @return @c true while the editor window (or a child of it) has keyboard focus.
    ///         Global editor shortcuts must stand down then.
    bool IsFocused() const { return m_Focused; }

    bool HasUnsavedChanges() const;
    bool SaveAll();

    /// Marks the line a Lua error points at ("scripts/foo.lua:12: message") in any open tab.
    void ReportLuaError(const std::string& message);
    void ClearErrorMarkers();

    /// Asked to open a file in the external editor (toolbar button).
    std::function<void(const std::filesystem::path& file, int line)> OnOpenExternal;
    /// Messages for the console.
    std::function<void(bool isError, const std::string& message)> OnLog;

private:
    struct Document;

    void DrawToolbar(Document* active);
    void DrawCloseConfirm();
    void PollExternalChanges();
    bool Save(Document& doc);
    bool Reload(Document& doc);
    void Close(size_t index);
    void Log(bool isError, const std::string& msg) { if (OnLog) OnLog(isError, msg); }

    std::vector<std::unique_ptr<Document>> m_Docs;
    int    m_ActiveIndex    = -1;
    int    m_SelectRequest  = -1;   ///< Tab to select on the next frame
    int    m_ConfirmClose   = -1;   ///< Tab waiting for "save changes?" answer
    bool   m_Focused        = false;
    bool   m_FocusRequest   = false;
    double m_LastPoll       = 0.0;
};
