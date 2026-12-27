/**
 * @file Editor.hpp
 * @brief Main editor class — owns the scene, all UI panels, and the undo stack.
 *
 * @ref Editor::Render() is called once per ImGui frame by @ref Application::RenderImGui().
 * Implementation is split across several translation units to keep each file focused:
 *
 * | File                  | Responsibility                                      |
 * |-----------------------|-----------------------------------------------------|
 * | Editor.cpp            | Render loop, menu bar, console, dock layout, gizmos |
 * | EditorHierarchy.cpp   | Entity creation, deletion, duplication, hierarchy UI |
 * | EditorInspector.cpp   | Per-component inspector panels                       |
 * | EditorProject.cpp     | Scene save / load / new + file dialogs               |
 */
#pragma once
#include "EditorTheme.hpp"
#include "EditorLayout.hpp"
#include "EditorSettings.hpp"
#include "SceneEntity.hpp"
#include "AssetBrowser.hpp"
#include "ScriptEditorPanel.hpp"
#include <imgui.h>
#include <imgui_internal.h>
#include <string>
#include <vector>
#include <memory>

class EditorViewport;
class GameViewport;

/// @brief Controls which project dialog (Save / Open / None) is currently open.
enum class ProjectDialogMode { None, Save, Open };

/// @brief What happens after the "unsaved changes" dialog is answered.
enum class LeaveAction { Quit, CloseProject };

/// @brief Editor — orchestrates all editor panels and owns the scene entity list.
class Editor
{
public:
    Editor();
    ~Editor() = default;

    /**
     * @brief Renders the entire editor UI for one frame.
     * @param scene      Scene viewport (may be @c nullptr before init).
     * @param game       Game viewport (may be @c nullptr before init).
     * @param deltaTime  Seconds since the last frame.
     */
    void Render(EditorViewport* scene, GameViewport* game, float deltaTime);

    /// @return @c true while the scene is in Play mode.
    bool IsPlaying() const { return m_Playing; }

    /// @return @c true while the scene is paused in Play mode.
    bool IsPaused()  const { return m_Paused;  }

    /// @return Mutable reference to the scene entity list (used by @ref Application for rendering).
    std::vector<std::unique_ptr<SceneEntity>>& GetEntities() { return m_Entities; }

    /// @return The entity whose @ref CameraComponent::IsPrimary is @c true, or @c nullptr.
    SceneEntity* GetPrimaryCamera();

    /// @return The currently selected entity, or @c nullptr if nothing is selected.
    SceneEntity* GetSelectedEntity() { return m_Selected; }

    /// @return @c true once per click on Step (while paused); the caller advances one frame.
    bool ConsumeStepRequest() { bool s = m_StepRequested; m_StepRequested = false; return s; }

    /**
     * @brief Called when the user closes the main window.
     * @return @c true if the app may exit now; @c false if the scene or a script has
     *         unsaved changes (a "save before leaving?" dialog is shown and closes the app itself).
     */
    bool RequestClose() { return RequestLeave(LeaveAction::Quit); }

    /// Loads the scene the current project was last saved or opened with, if any.
    void OpenStartupScene();

    /// @return @c true once after File > Project Manager (changes already saved or discarded).
    bool ConsumeCloseProjectRequest() { bool r = m_CloseProjectRequested; m_CloseProjectRequested = false; return r; }

private:
    // Play mode
    void TogglePlay();
    void TogglePause();
    void CapturePlaySnapshot();
    void RestorePlaySnapshot();

    // Atalhos globais (Ctrl+S, Ctrl+D, F...)
    void HandleShortcuts(EditorViewport* scene);
    void UndoLastTransform();
    void OpenSaveDialog();
    void OpenLoadDialog();
    void SaveOrSaveAs();
    // Layout
    void BuildDockLayout();

    // Painéis
    void DrawMenuBar();
    void DrawHierarchy();
    void DrawInspector();
    void DrawConsole();
    void DrawPreferences();
    void DrawExitConfirm();

    // Alterações não salvas
    bool RequestLeave(LeaveAction action);   ///< @c true = pode sair já; senão abre o modal
    void FinishLeave();
    bool HasUnsavedScene() const;
    void MarkSceneClean();                   ///< depois de salvar, abrir ou criar uma cena
    bool SaveSceneBeforeLeaving();

    // Scripts / editor de código
    void OpenScript(const std::string& path, int line = 0);           ///< built-in ou externo, conforme a preferência
    void OpenScriptExternally(const std::string& path, int line = 0);
    void OnAssetOpened(const AssetEntry& entry);                      ///< duplo clique no Asset Browser
    void CreateScriptFor(SceneEntity& e);                             ///< cria scripts/<nome>.lua com um modelo

    // Hierarquia helpers
    void DrawEntityNode(SceneEntity& entity);
    void AddEntity(const std::string& name);
    void AddCameraEntity();
    void AddPrimitiveEntity(const std::string& name, const std::string& primitive);
    void AddEntityFromAsset(const std::string& relativePath);
    void DeleteEntity(uint32_t id);
    void DuplicateEntity(uint32_t id);
    void DeselectAll();

    // Projeto
    void NewProject();
    bool SaveProject(const std::string& path);
    bool LoadProject(const std::string& path);
    void DrawProjectDialog();

    /// Whole scene as JSON (same format as the scene files, plus entity IDs).
    std::string SerializeScene() const;
    /// Replaces the scene with @p json. With @p keepIds the entities get their
    /// saved IDs back, so selection, undo and script state still match.
    bool        DeserializeScene(const std::string& json, bool keepIds);

    // Inspector helpers
    void DrawTransformComponent(SceneEntity& e);
    void DrawCameraComponent(SceneEntity& e);
    void DrawMeshRendererComponent(SceneEntity& e);
    void DrawDirectionalLightComponent(SceneEntity& e);
    void DrawScriptComponent(SceneEntity& e);
    void DrawAudioListenerComponent(SceneEntity& e);
    void DrawAudioSourceComponent(SceneEntity& e);
    void DrawVec3Control(const char* label, glm::vec3& values, float resetValue = 0.0f);

    // Util
    void Log(LogLevel level, const std::string& msg);
    void PushAccentColor();
    void PopAccentColor();

    // Estado
    DockIDs m_Docks;
    bool    m_LayoutBuilt = false;   ///< layout conferido neste run
    bool    m_LayoutReset = false;   ///< View > Reset Layout pedido
    int     m_FocusSceneFrames = 0;  ///< seleciona a aba Scene depois de montar o layout

    // Cena — inicia VAZIA
    std::vector<std::unique_ptr<SceneEntity>> m_Entities;
    SceneEntity*                              m_Selected = nullptr;
    uint32_t                                  m_DeletePending    = 0;
    uint32_t                                  m_DuplicatePending = 0;

    // Console
    std::vector<LogEntry> m_Logs;
    bool                  m_ScrollToBottom = false;
    char                  m_ConsoleInput[256] = {};
    bool                  m_ShowInfo  = true;
    bool                  m_ShowWarn  = true;
    bool                  m_ShowError = true;

    // Projeto
    std::string         m_ProjectPath;         ///< Caminho do projeto atual (vazio = sem projeto)
    std::string         m_ProjectName = "Untitled";
    ProjectDialogMode   m_ProjectDialog   = ProjectDialogMode::None;
    char                m_ProjectFileBuf[512] = {};
    bool                m_NewProjectConfirm   = false;

    // Playback
    bool m_Playing       = false;
    bool m_Paused        = false;
    bool m_StepRequested = false;

    // Cena inteira no momento do Play, restaurada no Stop. Antes só transform e
    // "active" voltavam: entidade apagada ou componente removido no Play sumia de vez.
    std::string m_PlaySnapshot;

    // Asset browser
    AssetBrowser       m_AssetBrowser;

    // Editor de código e preferências
    ScriptEditorPanel  m_ScriptEditor;
    bool               m_ShowScriptEditor = false;
    EditorSettings     m_Settings;
    bool               m_ShowPreferences  = false;
    bool               m_ExitConfirm      = false;   ///< abre o modal "salvar antes de sair?"
    bool               m_ForceClose       = false;   ///< usuário já respondeu ao modal
    LeaveAction        m_PendingLeave     = LeaveAction::Quit;
    bool               m_CloseProjectRequested = false;
    std::string        m_CleanScene;                 ///< cena serializada no último salvar/abrir

    // Undo — histórico de transforms antes de cada operação do gizmo
    struct UndoRecord { uint32_t entityID; TransformComponent transform; };
    std::vector<UndoRecord> m_UndoStack;
    bool m_GizmoWasUsing = false;

    // Referências a engines externos
    class LuaScriptEngine* m_ScriptEngine = nullptr;
    class AudioEngine*     m_AudioEngine  = nullptr;

public:
    /// Also routes Lua print() and script errors into the Console panel.
    void SetScriptEngine(LuaScriptEngine* engine);
    void SetAudioEngine(AudioEngine*      engine) { m_AudioEngine  = engine; }
};