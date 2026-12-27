/**
 * @file Editor.cpp
 * @brief Core editor orchestration: main render loop, menu bar, console, dock layout,
 *        script editing and preferences.
 *
 * Entity management lives in EditorHierarchy.cpp, component inspection in
 * EditorInspector.cpp, and project save/load in EditorProject.cpp.
 */

#include "Editor.hpp"
#include "EditorIcons.hpp"
#include "EditorViewport.hpp"
#include "GameViewport.hpp"
#include "Application.hpp"
#include "AssetLoader.hpp"
#include "Platform.hpp"
#include "Project.hpp"
#include "Window.hpp"
#include "LuaScriptEngine.hpp"
#include "Model.hpp"
#include <GLFW/glfw3.h>
#include <imgui.h>
#include <imgui_internal.h>
#include <glm/gtc/type_ptr.hpp>
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstring>
#include <fstream>

#ifdef FE_HAS_IMGUIZMO
#include <ImGuizmo.h>
#endif

namespace fs = std::filesystem;

// ─────────────────────────────────────────────────────────────────────────────
//  Constructor
// ─────────────────────────────────────────────────────────────────────────────

Editor::Editor()
{
    Log(LogLevel::Info,    "FractalEngine started.");
    Log(LogLevel::Success, "OpenGL 4.6 Core loaded.");

    m_Settings.Load(EditorSettings::DefaultPath());

    m_AssetBrowser.OnOpen = [this](const AssetEntry& e) { OnAssetOpened(e); };
    m_AssetBrowser.OnOpenExternal = [this](const AssetEntry& e) {
        OpenScriptExternally(Platform::ToUtf8(e.absolutePath));
    };

    m_ScriptEditor.OnLog = [this](bool isError, const std::string& msg) {
        Log(isError ? LogLevel::Error : LogLevel::Info, msg);
    };
    m_ScriptEditor.OnOpenExternal = [this](const fs::path& file, int line) {
        OpenScriptExternally(Platform::ToUtf8(file), line);
    };

    MarkSceneClean();
}

void Editor::OpenStartupScene()
{
    const ProjectInfo* project = Project::Current();
    if (!project) return;
    Log(LogLevel::Info, "Projeto: " + project->Name + "  (" +
                        Platform::ToUtf8(project->Root.lexically_normal().make_preferred()) + ")");

    if (!project->LastScene.empty()) {
        const fs::path scene = AssetLoader::resolve(project->LastScene);
        std::error_code ec;
        if (fs::exists(scene, ec)) LoadProject(Platform::ToUtf8(scene));
        else Log(LogLevel::Warning, "A última cena do projeto não existe mais: " + project->LastScene);
    }
    MarkSceneClean();
}

// ─────────────────────────────────────────────────────────────────────────────
//  Utility helpers
// ─────────────────────────────────────────────────────────────────────────────

// Acha "algo.lua:12:" na mensagem, para o console poder abrir o script na linha.
static bool FindScriptLocation(const std::string& msg, std::string& file, int& line)
{
    for (size_t pos = msg.find(".lua:"); pos != std::string::npos; pos = msg.find(".lua:", pos + 1)) {
        size_t numStart = pos + 5, numEnd = numStart;
        while (numEnd < msg.size() && std::isdigit((unsigned char)msg[numEnd])) ++numEnd;
        if (numEnd == numStart) continue;

        // Volta até o início do caminho: para em espaço, aspas ou no ':' de "Nome :: OnUpdate:"
        size_t start = pos;
        while (start > 0) {
            const char c = msg[start - 1];
            if (c == ' ' || c == '"' || c == '\'' || c == '\t' || c == '(') break;
            if (c == ':' && !(start >= 2 && std::isalpha((unsigned char)msg[start - 2]) &&
                              (start < 3 || !std::isalnum((unsigned char)msg[start - 3])))) break;  // mantém "C:"
            --start;
        }
        file = msg.substr(start, pos + 4 - start);
        if (file.rfind("...", 0) == 0) file.erase(0, 3);   // Lua encurta nomes longos com "..."
        line = std::stoi(msg.substr(numStart, numEnd - numStart));
        return !file.empty();
    }
    return false;
}

void Editor::Log(LogLevel level, const std::string& msg)
{
    LogEntry entry{ level, msg, {}, 0 };
    FindScriptLocation(msg, entry.File, entry.Line);
    m_Logs.push_back(std::move(entry));

    // Um script com erro em OnUpdate não para (é desligado), mas print() por frame
    // pode encher a memória: guarda só as últimas mensagens.
    constexpr size_t kMaxLogs = 2000;
    if (m_Logs.size() > kMaxLogs)
        m_Logs.erase(m_Logs.begin(), m_Logs.begin() + (ptrdiff_t)(m_Logs.size() - kMaxLogs));
    m_ScrollToBottom = true;
}

void Editor::PushAccentColor()
{
    ImGui::PushStyleColor(ImGuiCol_Button,        EditorTheme::Color::Accent);
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, EditorTheme::Color::AccentHover);
    ImGui::PushStyleColor(ImGuiCol_ButtonActive,  EditorTheme::Color::AccentActive);
}

void Editor::PopAccentColor() { ImGui::PopStyleColor(3); }

void Editor::DeselectAll()
{
    m_Selected = nullptr;
    for (auto& e : m_Entities) e->Selected = false;
}

SceneEntity* Editor::GetPrimaryCamera()
{
    for (auto& e : m_Entities)
        if (e->HasCamera() && e->Camera->IsPrimary)
            return e.get();
    return nullptr;
}

void Editor::SetScriptEngine(LuaScriptEngine* engine)
{
    m_ScriptEngine = engine;
    if (!engine) return;
    engine->SetLogCallback([this](bool isError, const std::string& msg) {
        Log(isError ? LogLevel::Error : LogLevel::Info, msg);
        if (isError) m_ScriptEditor.ReportLuaError(msg);
    });
}

// ─────────────────────────────────────────────────────────────────────────────
//  Scripts
// ─────────────────────────────────────────────────────────────────────────────

void Editor::OpenScript(const std::string& path, int line)
{
    if (path.empty()) return;
    if (m_Settings.PreferExternalEditor) {
        OpenScriptExternally(path, line);
        return;
    }
    if (m_ScriptEditor.Open(AssetLoader::resolve(path), line))
        m_ShowScriptEditor = true;
}

void Editor::OpenScriptExternally(const std::string& path, int line)
{
    if (path.empty()) return;
    std::string err;
    if (OpenInExternalEditor(m_Settings, AssetLoader::resolve(path), line, &err))
        Log(LogLevel::Info, std::string("Aberto em ") + ExternalEditorLabel(m_Settings.ExternalEditor) +
                            ": " + AssetLoader::displayName(AssetLoader::resolve(path)));
    else
        Log(LogLevel::Error, "Editor externo: " + err);
}

void Editor::OnAssetOpened(const AssetEntry& entry)
{
    switch (entry.category) {
        case AssetFilterType::Mesh:
            AddEntityFromAsset(entry.relativePath);
            break;
        case AssetFilterType::Scene:
            if (entry.ext == "json") LoadProject(Platform::ToUtf8(entry.absolutePath));
            break;
        default:
            if (AssetBrowser::IsTextAsset(entry))
                OpenScript(entry.relativePath);
            else
                Platform::OpenWithDefaultApp(entry.absolutePath);
            break;
    }
}

static std::string SanitizeFileName(const std::string& name)
{
    std::string out;
    for (unsigned char c : name) {
        if (std::isalnum(c) || c == '_' || c == '-') out += (char)std::tolower(c);
        else if (c == ' ' && !out.empty() && out.back() != '_') out += '_';
    }
    while (!out.empty() && out.back() == '_') out.pop_back();
    return out.empty() ? "script" : out;
}

void Editor::CreateScriptFor(SceneEntity& e)
{
    const fs::path dir = AssetLoader::assetsRoot() / "scripts";
    std::error_code ec;
    fs::create_directories(dir, ec);

    // Não sobrescreve: player.lua, player_2.lua, ...
    const std::string base = SanitizeFileName(e.Tag.Name);
    fs::path file = dir / (base + ".lua");
    for (int n = 2; fs::exists(file, ec); ++n)
        file = dir / (base + "_" + std::to_string(n) + ".lua");

    std::ofstream out(file, std::ios::binary);
    if (!out.is_open()) {
        Log(LogLevel::Error, "Não foi possível criar " + Platform::ToUtf8(file));
        return;
    }
    out << "-- " << e.Tag.Name << "\n"
           "-- self.position / self.rotation / self.scale (x, y, z), self.active, self.name\n"
           "-- input.down(\"W\"), input.pressed(\"Space\"), input.mouse_delta(), print(...)\n"
           "\n"
           "function OnStart()\n"
           "    self.speed = 3\n"
           "end\n"
           "\n"
           "function OnUpdate(dt)\n"
           "    -- self.rotation.y = self.rotation.y + 45 * dt\n"
           "end\n"
           "\n"
           "function OnDestroy()\n"
           "end\n";
    out.close();

    if (!e.HasScript()) e.Script = std::make_unique<ScriptComponent>();
    e.Script->scriptPath = AssetLoader::displayName(file);
    e.Script->loaded     = false;
    e.Script->lastError.clear();
    m_AssetBrowser.Refresh();
    Log(LogLevel::Success, "Script criado: " + e.Script->scriptPath);
    OpenScript(e.Script->scriptPath, 10);
}

// ─────────────────────────────────────────────────────────────────────────────
//  Play mode
// ─────────────────────────────────────────────────────────────────────────────

void Editor::CapturePlaySnapshot()
{
    m_PlaySnapshot = SerializeScene();
}

void Editor::RestorePlaySnapshot()
{
    if (!m_PlaySnapshot.empty())
        DeserializeScene(m_PlaySnapshot, /*keepIds=*/true);
    m_PlaySnapshot.clear();
}

// O Application detecta a transição de m_Playing no frame seguinte e chama
// OnStart/OnStop dos scripts. Restaurar aqui, antes disso, é seguro porque
// OnDestroy não sincroniza o estado de volta para as entidades.
void Editor::TogglePlay()
{
    m_Playing = !m_Playing;
    m_Paused  = false;
    if (m_Playing) {
        // O Play lê os scripts do disco: sem isso rodaria a versão antiga do arquivo
        if (m_ScriptEditor.HasUnsavedChanges()) m_ScriptEditor.SaveAll();
        m_ScriptEditor.ClearErrorMarkers();
        CapturePlaySnapshot();
        Log(LogLevel::Info, "Play started.");
    } else {
        RestorePlaySnapshot();
        Log(LogLevel::Info, "Play stopped. Scene restored.");
    }
}

void Editor::TogglePause()
{
    if (!m_Playing) return;
    m_Paused = !m_Paused;
    Log(LogLevel::Info, m_Paused ? "Paused." : "Resumed.");
}

// ─────────────────────────────────────────────────────────────────────────────
//  Shortcuts and undo
// ─────────────────────────────────────────────────────────────────────────────

void Editor::UndoLastTransform()
{
    if (m_UndoStack.empty()) return;
    const auto rec = m_UndoStack.back();
    m_UndoStack.pop_back();
    for (auto& e : m_Entities)
        if (e->ID == rec.entityID) { e->Transform = rec.transform; break; }
}

void Editor::OpenSaveDialog()
{
    if (Platform::HasNativeDialogs()) {
        const fs::path current = Platform::FromUtf8(m_ProjectPath);
        const fs::path dir  = m_ProjectPath.empty() ? AssetLoader::assetsRoot() / "scenes" : current.parent_path();
        const std::string name = m_ProjectPath.empty() ? "untitled.json" : Platform::ToUtf8(current.filename());
        const fs::path file = Platform::PickSaveFile("Salvar cena", dir, name, "Cenas (*.json)", "*.json", "json");
        if (!file.empty()) SaveProject(Platform::ToUtf8(file));
        return;
    }
    m_ProjectDialog = ProjectDialogMode::Save;
    const char* initial = m_ProjectPath.empty() ? "scenes/untitled.json" : m_ProjectPath.c_str();
    std::strncpy(m_ProjectFileBuf, initial, sizeof(m_ProjectFileBuf) - 1);
}

void Editor::OpenLoadDialog()
{
    if (Platform::HasNativeDialogs()) {
        const fs::path dir = m_ProjectPath.empty() ? AssetLoader::assetsRoot() / "scenes"
                                                   : Platform::FromUtf8(m_ProjectPath).parent_path();
        const fs::path file = Platform::PickOpenFile("Abrir cena", dir, "Cenas (*.json)", "*.json");
        if (!file.empty()) LoadProject(Platform::ToUtf8(file));
        return;
    }
    m_ProjectDialog = ProjectDialogMode::Open;
    const char* initial = m_ProjectPath.empty() ? "scenes/" : m_ProjectPath.c_str();
    std::strncpy(m_ProjectFileBuf, initial, sizeof(m_ProjectFileBuf) - 1);
}

void Editor::SaveOrSaveAs()
{
    if (m_ProjectPath.empty()) OpenSaveDialog();
    else                       SaveProject(m_ProjectPath);
}

void Editor::HandleShortcuts(EditorViewport* scene)
{
    // O editor de código tem os próprios atalhos (Ctrl+S salva o script, Delete
    // apaga texto). Ele não marca WantTextInput, então sem esse teste Delete
    // apagava a entidade selecionada e Ctrl+D a duplicava.
    if (m_ScriptEditor.IsFocused()) return;

    const ImGuiIO& io = ImGui::GetIO();
    const bool ctrl = io.KeyCtrl;

    if (ctrl && ImGui::IsKeyPressed(ImGuiKey_S, false)) SaveOrSaveAs();

    // Os demais atalhos não podem disparar enquanto o usuário digita num campo
    if (io.WantTextInput) return;

    if (ctrl && ImGui::IsKeyPressed(ImGuiKey_O, false)) OpenLoadDialog();
    if (ctrl && ImGui::IsKeyPressed(ImGuiKey_N, false)) m_NewProjectConfirm = true;
    if (ctrl && ImGui::IsKeyPressed(ImGuiKey_Z) && !ImGui::IsAnyItemActive()) UndoLastTransform();
    if ((ctrl && ImGui::IsKeyPressed(ImGuiKey_P, false)) || ImGui::IsKeyPressed(ImGuiKey_F5, false)) TogglePlay();

    if (!m_Selected) return;

    if (ctrl && ImGui::IsKeyPressed(ImGuiKey_D, false))
        m_DuplicatePending = m_Selected->ID;
    if (ImGui::IsKeyPressed(ImGuiKey_Delete, false) && !ImGui::IsAnyItemActive())
        m_DeletePending = m_Selected->ID;

    // F: enquadra a entidade selecionada
    if (scene && scene->IsHovered() && !ctrl && ImGui::IsKeyPressed(ImGuiKey_F, false)) {
        const auto& t = m_Selected->Transform;
        float radius = 0.5f;
        if (m_Selected->HasMeshRenderer() && m_Selected->MeshRenderer->HasModel()) {
            const auto& m = *m_Selected->MeshRenderer->model;
            radius = glm::length(m.boundsMax - m.boundsMin) * 0.5f;
        }
        radius *= std::max({ std::abs(t.Scale.x), std::abs(t.Scale.y), std::abs(t.Scale.z) });
        scene->GetCamera().Focus(t.Position, std::max(radius * 2.5f, 2.0f));
    }
}

// ─────────────────────────────────────────────────────────────────────────────
//  Unsaved changes (quit, close project)
// ─────────────────────────────────────────────────────────────────────────────

void Editor::MarkSceneClean()
{
    m_CleanScene = SerializeScene();
}

bool Editor::HasUnsavedScene() const
{
    // No Play a cena está alterada pelos scripts; o que conta é como ela estava antes
    return (m_Playing ? m_PlaySnapshot : SerializeScene()) != m_CleanScene;
}

bool Editor::RequestLeave(LeaveAction action)
{
    if (m_ForceClose) return true;
    if (!HasUnsavedScene() && !m_ScriptEditor.HasUnsavedChanges()) return true;
    m_PendingLeave = action;
    m_ExitConfirm  = true;
    return false;
}

void Editor::FinishLeave()
{
    if (m_PendingLeave == LeaveAction::CloseProject) {
        m_CloseProjectRequested = true;
        return;
    }
    m_ForceClose = true;
    glfwSetWindowShouldClose(Application::Get().GetWindow().GetNativeWindow(), GLFW_TRUE);
}

bool Editor::SaveSceneBeforeLeaving()
{
    if (m_Playing) TogglePlay();   // volta a cena de antes do Play, que é a que se salva

    if (!m_ProjectPath.empty()) return SaveProject(m_ProjectPath);

    // Cena nunca salva: scenes/untitled.json, sem sobrescrever outra
    const fs::path dir = AssetLoader::assetsRoot() / "scenes";
    fs::path file = dir / "untitled.json";
    std::error_code ec;
    for (int n = 2; fs::exists(file, ec); ++n)
        file = dir / ("untitled_" + std::to_string(n) + ".json");
    return SaveProject(Platform::ToUtf8(file));
}

// ─────────────────────────────────────────────────────────────────────────────
//  Main render frame
// ─────────────────────────────────────────────────────────────────────────────

void Editor::Render(EditorViewport* scene, GameViewport* game, float deltaTime)
{
    // Full-screen host window that owns the dockspace and menu bar
    ImGuiViewport* vp = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(vp->WorkPos);
    ImGui::SetNextWindowSize(vp->WorkSize);
    ImGui::SetNextWindowViewport(vp->ID);

    ImGuiWindowFlags hostFlags =
        ImGuiWindowFlags_NoTitleBar  | ImGuiWindowFlags_NoCollapse  |
        ImGuiWindowFlags_NoResize    | ImGuiWindowFlags_NoMove      |
        ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_NoNavFocus |
        ImGuiWindowFlags_MenuBar     | ImGuiWindowFlags_NoScrollbar |
        ImGuiWindowFlags_NoScrollWithMouse;

    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding,   0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding,    { 0.0f, 0.0f });
    ImGui::PushStyleColor(ImGuiCol_WindowBg, EditorTheme::Color::BgDeep);
    ImGui::Begin("##Host", nullptr, hostFlags);
    ImGui::PopStyleColor();
    ImGui::PopStyleVar(3);

    DrawMenuBar();

    // O layout padrão só é montado se o imgui.ini não tiver um (ou se pedido em
    // View > Reset Layout). Antes ele era refeito a cada execução, jogando fora o
    // arranjo do usuário. Tem que vir antes de DockSpace() no frame.
    m_Docks.Root = ImGui::GetID("DockSpace");
    if (!m_LayoutBuilt) {
        const bool haveSavedLayout =
            ImGui::DockBuilderGetNode(m_Docks.Root) != nullptr &&
            ImGui::FindWindowSettingsByID(ImHashStr("###Scene")) != nullptr;
        if (m_LayoutReset || !haveSavedLayout) BuildDockLayout();
        m_LayoutBuilt = true;
        m_LayoutReset = false;
    }
    ImGui::DockSpace(m_Docks.Root, { 0, 0 }, ImGuiDockNodeFlags_None);

    ImGui::End();

    // Panels
    DrawHierarchy();
    DrawInspector();
    m_AssetBrowser.Draw();
    DrawConsole();
    m_ScriptEditor.Draw(&m_ShowScriptEditor);

    // Deferred entity operations (must happen outside the hierarchy iteration)
    if (m_DeletePending) {
        DeleteEntity(m_DeletePending);
        m_DeletePending = 0;
    }
    if (m_DuplicatePending) {
        DuplicateEntity(m_DuplicatePending);
        m_DuplicatePending = 0;
    }

    // Project dialogs (outside host window to maintain correct z-order)
    DrawProjectDialog();
    DrawPreferences();
    DrawExitConfirm();

    // ── Scene viewport ────────────────────────────────────────────────────────
    if (scene)
    {
        scene->Begin(deltaTime);

        if (m_Selected && scene->IsVisible())
        {
            // Directional lights can only be rotated, not translated
            if (m_Selected->HasDirectionalLight() &&
                scene->GetGizmoMode() != GizmoMode::Rotate)
                scene->SetGizmoMode(GizmoMode::Rotate);

#ifdef FE_HAS_IMGUIZMO
            // Recompose to matrix using ImGuizmo convention (prevents Euler drift)
            float tArr[3] = { m_Selected->Transform.Position.x,
                               m_Selected->Transform.Position.y,
                               m_Selected->Transform.Position.z };
            float rArr[3] = { m_Selected->Transform.Rotation.x,
                               m_Selected->Transform.Rotation.y,
                               m_Selected->Transform.Rotation.z };
            float sArr[3] = { m_Selected->Transform.Scale.x,
                               m_Selected->Transform.Scale.y,
                               m_Selected->Transform.Scale.z };
            glm::mat4 transform;
            ImGuizmo::RecomposeMatrixFromComponents(tArr, rArr, sArr,
                glm::value_ptr(transform));

            // Snapshot for Ctrl+Z before the drag starts
            TransformComponent preSnap = m_Selected->Transform;
            scene->DrawGizmo(transform);

            bool isUsing = ImGuizmo::IsUsing();
            if (!m_GizmoWasUsing && isUsing)
                m_UndoStack.push_back({ m_Selected->ID, preSnap });
            m_GizmoWasUsing = isUsing;

            if (isUsing)
            {
                ImGuizmo::DecomposeMatrixToComponents(
                    glm::value_ptr(transform), tArr, rArr, sArr);
                m_Selected->Transform.Position = { tArr[0], tArr[1], tArr[2] };
                m_Selected->Transform.Rotation = { rArr[0], rArr[1], rArr[2] };
                m_Selected->Transform.Scale = {
                    std::max(0.001f, sArr[0]),
                    std::max(0.001f, sArr[1]),
                    std::max(0.001f, sArr[2]) };
            }
#else
            glm::mat4 transform = m_Selected->Transform.GetMatrix();
            scene->DrawGizmo(transform);
#endif
        }

        HandleShortcuts(scene);

        // Drag-drop from AssetBrowser onto the viewport
        if (scene->HasPendingDrop())
            AddEntityFromAsset(scene->TakePendingDrop());

        scene->End();
    }

    // ── Game viewport ─────────────────────────────────────────────────────────
    if (game)
    {
        game->Begin(
            m_Playing, m_Paused,
            [this]{ TogglePlay(); },
            [this]{ TogglePause(); },
            [this]{ m_StepRequested = true; }
        );
        game->End();
    }

    if (m_FocusSceneFrames > 0) {
        ImGui::SetWindowFocus("###Scene");
        --m_FocusSceneFrames;
    }

    // Teclado dos scripts fica mudo enquanto o usuário digita em algum campo
    if (m_ScriptEngine)
        m_ScriptEngine->SetKeyboardBlocked(ImGui::GetIO().WantTextInput || m_ScriptEditor.IsFocused());
}

// ─────────────────────────────────────────────────────────────────────────────
//  Dock layout (first run, or View > Reset Layout)
// ─────────────────────────────────────────────────────────────────────────────

void Editor::BuildDockLayout()
{
    ImGuiID root = m_Docks.Root;
    ImGui::DockBuilderRemoveNode(root);
    ImGui::DockBuilderAddNode(root, ImGuiDockNodeFlags_DockSpace);
    ImGui::DockBuilderSetNodeSize(root, ImGui::GetMainViewport()->WorkSize);

    ImGui::DockBuilderSplitNode(root, ImGuiDir_Left, 0.18f,
        &m_Docks.Left, &m_Docks.Center);
    ImGui::DockBuilderSplitNode(m_Docks.Center, ImGuiDir_Right, 0.22f,
        &m_Docks.Right, &m_Docks.Center);
    ImGui::DockBuilderSplitNode(m_Docks.Center, ImGuiDir_Down, 0.32f,
        &m_Docks.Bottom, &m_Docks.Center);
    ImGui::DockBuilderSplitNode(m_Docks.Bottom, ImGuiDir_Left, 0.55f,
        &m_Docks.BottomLeft, &m_Docks.BottomRight);

    // Os nomes usam "###id": o texto visível (com ícone) pode mudar sem perder o layout
    ImGui::DockBuilderDockWindow("###Hierarchy",     m_Docks.Left);
    ImGui::DockBuilderDockWindow("###Inspector",     m_Docks.Right);
    ImGui::DockBuilderDockWindow("###Scene",         m_Docks.Center);
    ImGui::DockBuilderDockWindow("###Game",          m_Docks.Center);
    ImGui::DockBuilderDockWindow("###Script Editor", m_Docks.Center);
    ImGui::DockBuilderDockWindow("###Asset Browser", m_Docks.BottomLeft);
    ImGui::DockBuilderDockWindow("###Console",       m_Docks.BottomRight);

    ImGui::DockBuilderFinish(root);

    // A última janela encaixada no nó central (Game) abriria selecionada.
    // A tab bar só existe a partir do frame seguinte, por isso dois frames.
    m_FocusSceneFrames = 2;
}

// ─────────────────────────────────────────────────────────────────────────────
//  Menu bar
// ─────────────────────────────────────────────────────────────────────────────

void Editor::DrawMenuBar()
{
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, { 8.0f, 7.0f });   // barra mais alta
    ImGui::PushStyleColor(ImGuiCol_MenuBarBg, EditorTheme::Color::BgDeep);
    if (ImGui::BeginMenuBar())
    {
        ImGui::PushFont(EditorTheme::Fonts().Bold, 0.0f);
        ImGui::TextColored(EditorTheme::Color::Accent, ICON_FA_CUBES " FRACTAL");
        ImGui::PopFont();
        ImGui::SameLine(0, 4);
        ImGui::TextColored(EditorTheme::Color::TextDim, "ENGINE");
        ImGui::SameLine(0, 16);

        if (ImGui::BeginMenu("File"))
        {
            if (const ProjectInfo* project = Project::Current())
                ImGui::TextColored(EditorTheme::Color::TextDim, ICON_FA_CUBE "  %s", project->Name.c_str());
            ImGui::TextColored(EditorTheme::Color::TextDim, "Cena: %s", m_ProjectName.c_str());
            ImGui::Separator();

            if (ImGui::MenuItem(ICON_FA_FILE "  New Scene",         "Ctrl+N")) m_NewProjectConfirm = true;
            if (ImGui::MenuItem(ICON_FA_FOLDER_OPEN "  Open Scene", "Ctrl+O")) OpenLoadDialog();
            if (ImGui::MenuItem(ICON_FA_FLOPPY_DISK "  Save Scene", "Ctrl+S")) SaveOrSaveAs();
            if (ImGui::MenuItem("      Save As..."))                           OpenSaveDialog();
            ImGui::Separator();
            if (ImGui::MenuItem(ICON_FA_FOLDER "  Abrir pasta do projeto", nullptr, false, Project::Current() != nullptr))
                Platform::OpenWithDefaultApp(Project::Current()->Root);
            if (ImGui::MenuItem(ICON_FA_DIAGRAM_PROJECT "  Project Manager...") &&
                RequestLeave(LeaveAction::CloseProject))
                m_CloseProjectRequested = true;
            ImGui::Separator();
            ImGui::MenuItem("      Build", "Ctrl+B", false, false);   // ainda não existe pipeline de build
            ImGui::Separator();
            if (ImGui::MenuItem("      Exit", "Alt+F4"))
                glfwSetWindowShouldClose(Application::Get().GetWindow().GetNativeWindow(), GLFW_TRUE);
            ImGui::EndMenu();
        }
        if (ImGui::BeginMenu("Edit"))
        {
            if (ImGui::MenuItem(ICON_FA_ARROW_ROTATE_LEFT "  Undo Transform", "Ctrl+Z", false, !m_UndoStack.empty()))
                UndoLastTransform();
            ImGui::Separator();
            if (ImGui::MenuItem(ICON_FA_CLONE "  Duplicate", "Ctrl+D", false, m_Selected != nullptr))
                m_DuplicatePending = m_Selected->ID;
            if (ImGui::MenuItem(ICON_FA_TRASH_CAN "  Delete", "Del", false, m_Selected != nullptr))
                m_DeletePending = m_Selected->ID;
            ImGui::Separator();
            if (ImGui::MenuItem(ICON_FA_GEAR "  Preferences..."))
                m_ShowPreferences = true;
            ImGui::EndMenu();
        }
        if (ImGui::BeginMenu("Entity"))
        {
            if (ImGui::MenuItem(ICON_FA_CIRCLE_DOT "  Empty Entity")) AddEntity("Entity");
            if (ImGui::MenuItem(ICON_FA_CAMERA "  Camera"))           AddCameraEntity();
            ImGui::Separator();
            if (ImGui::MenuItem(ICON_FA_CUBE "  Cube"))               AddPrimitiveEntity("Cube",   "Cube");
            if (ImGui::MenuItem(ICON_FA_CIRCLE "  Sphere"))           AddPrimitiveEntity("Sphere", "Sphere");
            if (ImGui::MenuItem(ICON_FA_SQUARE "  Plane"))            AddPrimitiveEntity("Plane",  "Plane");
            ImGui::Separator();
            if (ImGui::MenuItem(ICON_FA_SUN "  Directional Light"))   AddEntity("Directional Light");
            // Ainda não existe componente de luz pontual: antes criava uma entidade vazia
            ImGui::MenuItem(ICON_FA_LIGHTBULB "  Point Light (em breve)", nullptr, false, false);
            ImGui::EndMenu();
        }
        if (ImGui::BeginMenu("View"))
        {
            ImGui::MenuItem(ICON_FA_CODE "  Script Editor", nullptr, &m_ShowScriptEditor);
            ImGui::Separator();
            if (ImGui::MenuItem("      Reset Layout")) {
                m_LayoutBuilt = false;
                m_LayoutReset = true;
            }
            ImGui::EndMenu();
        }

        // ── Centered Play / Pause / Step controls ────────────────────────────
        {
            const float btnW  = 36.0f;
            const float btnH  = ImGui::GetFrameHeight() - 6.0f;
            const float sp    = 4.0f;
            const float barW  = btnW * 3.0f + sp * 2.0f;
            float targetX = (ImGui::GetWindowWidth() - barW) * 0.5f;
            float curX    = ImGui::GetCursorPosX();
            ImGui::SetCursorPosX(targetX > curX ? targetX : curX);
            ImGui::SetCursorPosY(ImGui::GetCursorPosY() + 3.0f);
            ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, { 4.0f, 2.0f });
            ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing,  { sp, 0.0f });

            ImGui::PushStyleColor(ImGuiCol_Button,
                m_Playing ? ImVec4{0.70f,0.15f,0.15f,1.0f} : EditorTheme::Color::Accent);
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered,
                m_Playing ? ImVec4{0.90f,0.25f,0.25f,1.0f} : EditorTheme::Color::AccentHover);
            if (ImGui::Button(m_Playing ? ICON_FA_STOP "##mStop" : ICON_FA_PLAY "##mPlay", { btnW, btnH }))
                TogglePlay();
            ImGui::PopStyleColor(2);
            ImGui::SetItemTooltip(m_Playing ? "Stop  (Ctrl+P / F5)" : "Play  (Ctrl+P / F5)");
            ImGui::SameLine();

            ImGui::BeginDisabled(!m_Playing);
            ImGui::PushStyleColor(ImGuiCol_Button,
                m_Paused ? EditorTheme::Color::Warning : EditorTheme::Color::BgPanel);
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, EditorTheme::Color::BgHover);
            if (ImGui::Button(ICON_FA_PAUSE "##mPause", { btnW, btnH }))
                TogglePause();
            ImGui::PopStyleColor(2);
            ImGui::SetItemTooltip(m_Paused ? "Resume" : "Pause");
            ImGui::EndDisabled();
            ImGui::SameLine();

            ImGui::BeginDisabled(!m_Playing || !m_Paused);
            ImGui::PushStyleColor(ImGuiCol_Button,        EditorTheme::Color::BgPanel);
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, EditorTheme::Color::BgHover);
            if (ImGui::Button(ICON_FA_FORWARD_STEP "##mStep", { btnW, btnH }))
                m_StepRequested = true;
            ImGui::PopStyleColor(2);
            ImGui::SetItemTooltip("Avança um frame");
            ImGui::EndDisabled();

            ImGui::PopStyleVar(2);
        }

        ImGui::EndMenuBar();
    }
    ImGui::PopStyleColor();
    ImGui::PopStyleVar();
}

// ─────────────────────────────────────────────────────────────────────────────
//  Console panel
// ─────────────────────────────────────────────────────────────────────────────

void Editor::DrawConsole()
{
    ImGui::PushStyleColor(ImGuiCol_WindowBg, EditorTheme::Color::BgBase);
    if (ImGui::Begin(ICON_FA_TERMINAL "  Console###Console"))
    {
        if (ImGui::Button(ICON_FA_TRASH_CAN " Clear")) m_Logs.clear();

        auto filterToggle = [](const char* label, bool& on, const ImVec4& color) {
            ImGui::SameLine();
            ImGui::PushStyleColor(ImGuiCol_Text,   on ? color : EditorTheme::Color::TextDisabled);
            ImGui::PushStyleColor(ImGuiCol_Button, on ? EditorTheme::Color::BgPanel : EditorTheme::Color::None);
            if (ImGui::Button(label)) on = !on;
            ImGui::PopStyleColor(2);
        };
        int nInfo = 0, nWarn = 0, nErr = 0;
        for (const auto& e : m_Logs) {
            if      (e.Level == LogLevel::Warning) ++nWarn;
            else if (e.Level == LogLevel::Error)   ++nErr;
            else                                   ++nInfo;
        }
        char lbl[48];
        snprintf(lbl, sizeof(lbl), ICON_FA_CIRCLE_INFO " %d##fInfo", nInfo);
        filterToggle(lbl, m_ShowInfo, EditorTheme::Color::Info);
        snprintf(lbl, sizeof(lbl), ICON_FA_TRIANGLE_EXCLAMATION " %d##fWarn", nWarn);
        filterToggle(lbl, m_ShowWarn, EditorTheme::Color::Warning);
        snprintf(lbl, sizeof(lbl), ICON_FA_CIRCLE_XMARK " %d##fErr", nErr);
        filterToggle(lbl, m_ShowError, EditorTheme::Color::Error);
        ImGui::Separator();

        float inputH = ImGui::GetFrameHeightWithSpacing() + 8.0f;
        ImGui::PushStyleColor(ImGuiCol_ChildBg, EditorTheme::Color::BgDeep);
        ImGui::BeginChild("##logs",
            { 0, ImGui::GetContentRegionAvail().y - inputH }, ImGuiChildFlags_None);
        ImGui::PushFont(EditorTheme::Fonts().Mono, 0.0f);

        int index = 0;
        for (auto& entry : m_Logs)
        {
            ++index;
            bool visible = entry.Level == LogLevel::Warning ? m_ShowWarn
                         : entry.Level == LogLevel::Error   ? m_ShowError
                         :                                    m_ShowInfo;
            if (!visible) continue;

            ImVec4 col;
            const char* icon;
            switch (entry.Level)
            {
                case LogLevel::Warning: col = EditorTheme::Color::Warning; icon = ICON_FA_TRIANGLE_EXCLAMATION; break;
                case LogLevel::Error:   col = EditorTheme::Color::Error;   icon = ICON_FA_CIRCLE_XMARK;         break;
                case LogLevel::Success: col = EditorTheme::Color::Success; icon = ICON_FA_CIRCLE_CHECK;         break;
                default:                col = EditorTheme::Color::TextDim; icon = ICON_FA_CIRCLE_INFO;          break;
            }
            ImGui::TextColored(col, "%s", icon);
            ImGui::SameLine(0, 6);

            if (!entry.File.empty()) {
                // Mensagem que aponta para um script: clicar abre na linha do erro
                ImGui::PushID(index);
                ImGui::PushStyleColor(ImGuiCol_Text, entry.Level == LogLevel::Error ? col : EditorTheme::Color::TextNormal);
                if (ImGui::Selectable(entry.Message.c_str(), false, ImGuiSelectableFlags_None))
                    OpenScript(entry.File, entry.Line);
                ImGui::PopStyleColor();
                ImGui::SetItemTooltip("Abrir %s na linha %d", entry.File.c_str(), entry.Line);
                ImGui::PopID();
            } else {
                ImGui::PushStyleColor(ImGuiCol_Text, entry.Level == LogLevel::Info ? EditorTheme::Color::TextNormal : col);
                ImGui::TextUnformatted(entry.Message.c_str());
                ImGui::PopStyleColor();
            }
        }

        if (m_ScrollToBottom) {
            ImGui::SetScrollHereY(1.0f);
            m_ScrollToBottom = false;
        }
        ImGui::PopFont();
        ImGui::EndChild();
        ImGui::PopStyleColor();

        ImGui::Separator();
        ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x - 70.0f);
        ImGui::PushStyleColor(ImGuiCol_FrameBg, EditorTheme::Color::BgInput);
        bool enter = ImGui::InputTextWithHint("##cmd", "Lua  (ex.: print(1+1))", m_ConsoleInput,
            sizeof(m_ConsoleInput), ImGuiInputTextFlags_EnterReturnsTrue);
        ImGui::PopStyleColor();
        ImGui::SameLine();
        PushAccentColor();
        if (ImGui::Button(ICON_FA_PLAY " Run", { 62.0f, 0 }) || enter)
        {
            if (m_ConsoleInput[0] != '\0')
            {
                Log(LogLevel::Info, std::string("> ") + m_ConsoleInput);
                if (m_ScriptEngine) m_ScriptEngine->Execute(m_ConsoleInput);
                else                Log(LogLevel::Warning, "Lua indisponível.");
                m_ConsoleInput[0] = '\0';
            }
            ImGui::SetKeyboardFocusHere(-1);
        }
        PopAccentColor();
    }
    ImGui::End();
    ImGui::PopStyleColor();
}

// ─────────────────────────────────────────────────────────────────────────────
//  Preferences
// ─────────────────────────────────────────────────────────────────────────────

void Editor::DrawPreferences()
{
    if (m_ShowPreferences) {
        ImGui::OpenPopup("Preferences###prefs");
        m_ShowPreferences = false;
    }

    ImGui::SetNextWindowSize({ 560.0f, 0.0f }, ImGuiCond_Always);
    if (!ImGui::BeginPopupModal("Preferences###prefs", nullptr, ImGuiWindowFlags_NoResize))
        return;

    bool changed = false;

    ImGui::PushFont(EditorTheme::Fonts().Bold, 0.0f);
    ImGui::TextUnformatted(ICON_FA_CODE "  Editor de código");
    ImGui::PopFont();
    ImGui::Separator();
    ImGui::Spacing();

    ImGui::TextColored(EditorTheme::Color::TextDim, "Editor externo");
    ImGui::SetNextItemWidth(-1.0f);
    if (ImGui::BeginCombo("##extEditor", ExternalEditorLabel(m_Settings.ExternalEditor))) {
        for (int i = 0; i < (int)ExternalEditorKind::COUNT; ++i) {
            const auto kind = (ExternalEditorKind)i;
            if (ImGui::Selectable(ExternalEditorLabel(kind), kind == m_Settings.ExternalEditor)) {
                m_Settings.ExternalEditor = kind;
                changed = true;
            }
        }
        ImGui::EndCombo();
    }

    switch (m_Settings.ExternalEditor) {
        case ExternalEditorKind::VSCode:
            ImGui::TextColored(EditorTheme::Color::TextDim,
                Platform::IsOnPath("code") ? ICON_FA_CIRCLE_CHECK "  'code' encontrado no PATH. Abre a pasta do projeto e vai para a linha."
                                           : ICON_FA_TRIANGLE_EXCLAMATION "  'code' não está no PATH (VS Code > Shell Command: Install 'code').");
            break;
        case ExternalEditorKind::Cursor:
            ImGui::TextColored(EditorTheme::Color::TextDim,
                Platform::IsOnPath("cursor") ? ICON_FA_CIRCLE_CHECK "  'cursor' encontrado no PATH."
                                             : ICON_FA_TRIANGLE_EXCLAMATION "  'cursor' não está no PATH.");
            break;
        case ExternalEditorKind::Custom: {
            ImGui::TextColored(EditorTheme::Color::TextDim, "Comando  ({file}, {line}, {project})");
            char buf[512] = {};
            std::strncpy(buf, m_Settings.CustomCommand.c_str(), sizeof(buf) - 1);
            ImGui::SetNextItemWidth(-1.0f);
            if (ImGui::InputText("##customCmd", buf, sizeof(buf))) {
                m_Settings.CustomCommand = buf;
                changed = true;
            }
            break;
        }
        default:
            break;
    }

    ImGui::Spacing();
    if (ImGui::Checkbox("Duplo clique / Editar abrem no editor externo", &m_Settings.PreferExternalEditor))
        changed = true;
    ImGui::TextColored(EditorTheme::Color::TextDim,
        "Desligado: scripts abrem no Script Editor embutido.");

    ImGui::Spacing();
    ImGui::Separator();
    if (ImGui::Button("Fechar", { 100.0f, 0.0f }))
        ImGui::CloseCurrentPopup();

    if (changed && !m_Settings.Save(EditorSettings::DefaultPath()))
        Log(LogLevel::Warning, "Não foi possível salvar " + Platform::ToUtf8(EditorSettings::DefaultPath()));

    ImGui::EndPopup();
}

// ─────────────────────────────────────────────────────────────────────────────
//  Exit with unsaved scripts
// ─────────────────────────────────────────────────────────────────────────────

void Editor::DrawExitConfirm()
{
    if (m_ExitConfirm) {
        ImGui::OpenPopup("Alterações não salvas###exitConfirm");
        m_ExitConfirm = false;
    }

    ImGui::SetNextWindowSize({ 460.0f, 0.0f }, ImGuiCond_Always);
    if (!ImGui::BeginPopupModal("Alterações não salvas###exitConfirm", nullptr, ImGuiWindowFlags_NoResize))
        return;

    const bool scene   = HasUnsavedScene();
    const bool scripts = m_ScriptEditor.HasUnsavedChanges();
    const bool closing = m_PendingLeave == LeaveAction::CloseProject;

    ImGui::TextUnformatted(ICON_FA_TRIANGLE_EXCLAMATION "  Há alterações não salvas:");
    ImGui::Spacing();
    if (scene)   ImGui::BulletText("Cena \"%s\"", m_ProjectName.c_str());
    if (scripts) ImGui::BulletText("Scripts abertos no Script Editor");
    if (scene && m_ProjectPath.empty())
        ImGui::TextColored(EditorTheme::Color::TextDim, "A cena será salva em scenes/untitled.json.");
    ImGui::Spacing();

    PushAccentColor();
    if (ImGui::Button(closing ? "Salvar e fechar" : "Salvar e sair", { 130.0f, 0.0f })) {
        bool ok = true;
        if (scene)   ok = SaveSceneBeforeLeaving() && ok;
        if (scripts) ok = m_ScriptEditor.SaveAll() && ok;
        if (ok) FinishLeave();   // se algo falhou, o erro está no console e o editor fica aberto
        ImGui::CloseCurrentPopup();
    }
    PopAccentColor();
    ImGui::SameLine();
    if (ImGui::Button(closing ? "Fechar sem salvar" : "Sair sem salvar", { 140.0f, 0.0f })) {
        FinishLeave();
        ImGui::CloseCurrentPopup();
    }
    ImGui::SameLine();
    if (ImGui::Button("Cancelar", { 100.0f, 0.0f }) || ImGui::IsKeyPressed(ImGuiKey_Escape, false))
        ImGui::CloseCurrentPopup();

    ImGui::EndPopup();
}
