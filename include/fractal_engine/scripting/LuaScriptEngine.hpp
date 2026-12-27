/**
 * @file LuaScriptEngine.hpp
 * @brief Lua scripting engine — one isolated Lua environment per @ref ScriptComponent entity.
 *
 * Each script receives a @c self table bound to the entity's transform and state.
 *
 * ## Script API (available in every entity script)
 *
 * | Symbol               | Type        | Description                                  |
 * |----------------------|-------------|----------------------------------------------|
 * | `self.position.x/y/z`| read/write  | World-space position components.             |
 * | `self.rotation.x/y/z`| read/write  | Euler rotation in degrees.                   |
 * | `self.scale.x/y/z`   | read/write  | Scale components.                            |
 * | `self.name`          | read-only   | Entity display name.                         |
 * | `self.active`        | read/write  | Whether the entity is active.                |
 * | `print(msg)`         | function    | Appends a message to the editor console.     |
 * | `dt`                 | parameter   | Delta time argument passed to `OnUpdate(dt)` |
 * | `input.down(k)`      | function    | Key held. k = "W", "Space", "Left", "Shift"… |
 * | `input.pressed(k)`   | function    | Key went down this frame.                    |
 * | `input.released(k)`  | function    | Key went up this frame.                      |
 * | `input.mouse_down(b)`| function    | Mouse button held (0 left, 1 right, 2 mid).  |
 * | `input.mouse_delta()`| function    | Returns dx, dy in pixels since last frame.   |
 * | `input.scroll()`     | function    | Vertical scroll this frame.                  |
 *
 * Fields a script adds to `self` (e.g. `self.speed = 4`) persist across frames.
 *
 * ## Expected functions (all optional)
 * @code
 * function OnStart()  end          -- called once when Play mode begins
 * function OnUpdate(dt)  end       -- called every frame in Play mode
 * function OnDestroy()  end        -- called when Play mode ends
 * @endcode
 */
#pragma once
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

struct SceneEntity;
class InputManager;

/// @brief Lua-based scripting engine integrated with the editor's Play mode lifecycle.
class LuaScriptEngine
{
public:
    LuaScriptEngine();
    ~LuaScriptEngine();

    /**
     * @brief Creates the shared Lua state and registers built-in functions.
     * @return @c true on success.
     */
    bool Init();

    /// Closes the Lua state and releases all script environments.
    void Shutdown();

    /**
     * @brief Loads and runs @c OnStart() for every entity with a @ref ScriptComponent.
     * @param entities  Active scene entity list.
     */
    void OnStart(std::vector<std::unique_ptr<SceneEntity>>& entities);

    /**
     * @brief Syncs entity state to Lua, calls @c OnUpdate(dt), then syncs back.
     * @param entities  Active scene entity list.
     * @param dt        Delta time in seconds.
     */
    void OnUpdate(std::vector<std::unique_ptr<SceneEntity>>& entities, float dt);

    /**
     * @brief Calls @c OnDestroy() for every scripted entity and clears runtime state.
     * @param entities  Active scene entity list.
     */
    void OnStop(std::vector<std::unique_ptr<SceneEntity>>& entities);

    /**
     * @brief Reloads the script for a single entity (e.g. after editing the script file).
     * @param e  Entity whose @ref ScriptComponent::scriptPath should be compiled.
     * @return @c true if the script compiled without errors.
     */
    bool ReloadScript(SceneEntity& e);

    /// @return The last script error message, or an empty string if none.
    const std::string& GetLastError() const { return m_LastError; }

    /// @return @c true while Play mode is active (between @ref OnStart and @ref OnStop).
    bool IsRunning() const { return m_Running; }

    /// Receives every line produced by Lua @c print() and every script error.
    using LogCallback = std::function<void(bool isError, const std::string& message)>;
    void SetLogCallback(LogCallback cb) { m_Log = std::move(cb); }

    /// Source of the @c input table exposed to scripts. May be @c nullptr (input then reads as idle).
    void          SetInputManager(InputManager* input) { m_Input = input; }
    InputManager* GetInputManager() const              { return m_Input; }

    /// While @c true, @c input.down/pressed/released report every key as up. The editor
    /// sets it when the user is typing (console, inspector fields, code editor), so
    /// typing "w" in the console doesn't walk the player during Play.
    void SetKeyboardBlocked(bool blocked) { m_KeyboardBlocked = blocked; }
    bool IsKeyboardBlocked() const        { return m_KeyboardBlocked; }

    /**
     * @brief Runs a chunk of Lua in the global environment (editor console).
     *        Expressions are echoed back like the standalone interpreter does.
     * @return @c false if the code failed to compile or raised an error.
     */
    bool Execute(const std::string& code);

    /// Forwards a message to the log callback, or to stdout when none is set.
    void Print(const std::string& message, bool isError = false);

private:
    void SyncToLua   (SceneEntity& e);
    void SyncFromLua (SceneEntity& e);
    bool CallEntityFunc(SceneEntity& e, const char* funcName, std::optional<float> arg = std::nullopt);
    void RegisterInputApi();

    void* m_L = nullptr; ///< @c lua_State* stored as @c void* to keep lua.h out of downstream headers.
    bool  m_Running  = false;
    std::string   m_LastError;
    LogCallback   m_Log;
    InputManager* m_Input = nullptr;
    bool          m_KeyboardBlocked = false;
};
