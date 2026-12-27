/**
 * @file EditorHierarchy.cpp
 * @brief Hierarchy panel: entity list, entity creation, deletion, and duplication.
 *
 * Draws the left-side "Hierarchy" panel showing every SceneEntity in the scene.
 * Each entity row shows a type-colored badge strip, a visibility toggle, and
 * supports right-click context menus.
 */

#include "Editor.hpp"
#include "EditorIcons.hpp"
#include "AssetLoader.hpp"
#include "Model.hpp"
#include "PrimitiveMesh.hpp"
#include <imgui.h>
#include <algorithm>
#include <filesystem>

// ─────────────────────────────────────────────────────────────────────────────
//  Entity creation
// ─────────────────────────────────────────────────────────────────────────────

void Editor::AddEntity(const std::string& name)
{
    DeselectAll();
    auto e = std::make_unique<SceneEntity>(name);

    if (name == "Directional Light") {
        e->DirectionalLight = std::make_unique<DirectionalLightComponent>();
        e->Transform.Rotation = { 45.0f, -30.0f, 0.0f };
        Log(LogLevel::Info, "Directional Light added.");
    } else {
        Log(LogLevel::Info, "Entity created: " + name);
    }

    e->Selected = true;
    m_Selected  = e.get();
    m_Entities.push_back(std::move(e));
}

void Editor::AddCameraEntity()
{
    DeselectAll();
    auto e = std::make_unique<SceneEntity>("Camera");
    e->Camera = std::make_unique<CameraComponent>();
    if (GetPrimaryCamera()) e->Camera->IsPrimary = false;

    e->Transform.Position = { 0.0f, 5.0f, 10.0f };
    e->Transform.Rotation = { -20.0f, 0.0f, 0.0f };

    e->Selected = true;
    m_Selected  = e.get();
    Log(LogLevel::Info, "Camera added.");
    m_Entities.push_back(std::move(e));
}

void Editor::AddPrimitiveEntity(const std::string& name, const std::string& primitive)
{
    DeselectAll();
    auto e = std::make_unique<SceneEntity>(name);
    e->MeshRenderer = std::make_unique<MeshRendererComponent>();
    e->MeshRenderer->modelPath   = primitive;
    e->MeshRenderer->isPrimitive = true;

    auto model = PrimitiveMesh::byName(primitive);
    if (model) {
        e->MeshRenderer->model = model;
        Log(LogLevel::Success, "Primitive created: " + name);
    } else {
        Log(LogLevel::Error, "Failed to create primitive: " + primitive);
    }

    e->Selected = true;
    m_Selected  = e.get();
    m_Entities.push_back(std::move(e));
}

void Editor::AddEntityFromAsset(const std::string& relativePath)
{
    namespace fs = std::filesystem;
    std::string name = fs::path(relativePath).stem().string();
    if (name.empty()) name = "Entity";

    DeselectAll();
    auto e = std::make_unique<SceneEntity>(name);
    e->MeshRenderer = std::make_unique<MeshRendererComponent>();
    e->MeshRenderer->modelPath = relativePath;

    auto model = AssetLoader::loadModel(relativePath);
    if (model) {
        e->MeshRenderer->model = model;
        Log(LogLevel::Success, "Model instantiated: " + relativePath);
    } else {
        Log(LogLevel::Warning, "Model not loaded: " + relativePath);
    }

    e->Selected = true;
    m_Selected  = e.get();
    m_Entities.push_back(std::move(e));
}

// ─────────────────────────────────────────────────────────────────────────────
//  Entity removal and duplication
// ─────────────────────────────────────────────────────────────────────────────

void Editor::DeleteEntity(uint32_t id)
{
    m_Entities.erase(
        std::remove_if(m_Entities.begin(), m_Entities.end(),
            [id](const auto& e){ return e->ID == id; }),
        m_Entities.end()
    );
    if (m_Selected && m_Selected->ID == id)
        m_Selected = nullptr;
    Log(LogLevel::Info, "Entity removed.");
}

void Editor::DuplicateEntity(uint32_t id)
{
    for (const auto& src : m_Entities) {
        if (src->ID != id) continue;

        DeselectAll();
        auto copy = std::make_unique<SceneEntity>(src->Tag.Name + " (Copy)");
        copy->Active    = src->Active;
        copy->Transform = src->Transform;

        if (src->HasCamera()) {
            copy->Camera = std::make_unique<CameraComponent>(*src->Camera);
            copy->Camera->IsPrimary = false;
        }
        if (src->HasMeshRenderer())
            copy->MeshRenderer = std::make_unique<MeshRendererComponent>(*src->MeshRenderer);
        if (src->HasDirectionalLight())
            copy->DirectionalLight = std::make_unique<DirectionalLightComponent>(*src->DirectionalLight);
        if (src->HasScript()) {
            copy->Script = std::make_unique<ScriptComponent>(*src->Script);
            copy->Script->loaded = false;
        }
        if (src->HasAudioListener())
            copy->AudioListener = std::make_unique<AudioListenerComponent>(*src->AudioListener);
        if (src->HasAudioSource()) {
            copy->AudioSource = std::make_unique<AudioSourceComponent>(*src->AudioSource);
            copy->AudioSource->Playing      = false;
            copy->AudioSource->_startedOnce = false;
        }

        copy->Selected = true;
        m_Selected = copy.get();
        m_Entities.push_back(std::move(copy));
        Log(LogLevel::Info, "Entity duplicated.");
        return;
    }
}

// ─────────────────────────────────────────────────────────────────────────────
//  Hierarchy panel
// ─────────────────────────────────────────────────────────────────────────────

void Editor::DrawHierarchy()
{
    ImGui::PushStyleColor(ImGuiCol_WindowBg, EditorTheme::Color::BgBase);
    if (ImGui::Begin(ICON_FA_LIST_UL "  Hierarchy###Hierarchy"))
    {
        // Busca + botão de adicionar na mesma linha
        static char searchBuf[64] = {};
        const float addW = ImGui::GetFrameHeight();

        ImGui::PushStyleColor(ImGuiCol_FrameBg, EditorTheme::Color::BgInput);
        ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x - addW - ImGui::GetStyle().ItemSpacing.x);
        ImGui::InputTextWithHint("##search", ICON_FA_MAGNIFYING_GLASS "  Buscar", searchBuf, sizeof(searchBuf));
        ImGui::PopStyleColor();

        ImGui::SameLine();
        PushAccentColor();
        if (ImGui::Button(ICON_FA_PLUS "##addEntity", { addW, addW }))
            ImGui::OpenPopup("AddEntityPopup");
        PopAccentColor();
        ImGui::SetItemTooltip("Adicionar entidade");

        if (ImGui::BeginPopup("AddEntityPopup"))
        {
            ImGui::SeparatorText("Entities");
            if (ImGui::MenuItem(ICON_FA_CIRCLE_DOT "  Empty Entity")) AddEntity("Entity");
            if (ImGui::MenuItem(ICON_FA_CAMERA "  Camera"))           AddCameraEntity();
            ImGui::SeparatorText("Primitives");
            if (ImGui::MenuItem(ICON_FA_CUBE "  Cube"))               AddPrimitiveEntity("Cube",   "Cube");
            if (ImGui::MenuItem(ICON_FA_CIRCLE "  Sphere"))           AddPrimitiveEntity("Sphere", "Sphere");
            if (ImGui::MenuItem(ICON_FA_SQUARE "  Plane"))            AddPrimitiveEntity("Plane",  "Plane");
            ImGui::SeparatorText("Lights");
            if (ImGui::MenuItem(ICON_FA_SUN "  Directional Light"))   AddEntity("Directional Light");
            // Ainda não existe componente de luz pontual: antes criava uma entidade vazia
            ImGui::MenuItem(ICON_FA_LIGHTBULB "  Point Light (em breve)", nullptr, false, false);
            ImGui::EndPopup();
        }

        ImGui::TextColored(EditorTheme::Color::TextDim, "SCENE  %zu", m_Entities.size());
        ImGui::Separator();

        if (m_Entities.empty()) {
            ImGui::PushStyleColor(ImGuiCol_Text, EditorTheme::Color::TextDim);
            ImGui::TextWrapped("Cena vazia. Use " ICON_FA_PLUS " para adicionar entidades.");
            ImGui::PopStyleColor();
        }

        // unsigned char: ::tolower com char negativo (bytes UTF-8 de "ç", "ã") é UB
        auto lower = [](std::string s) {
            std::transform(s.begin(), s.end(), s.begin(),
                           [](unsigned char c) { return (char)std::tolower(c); });
            return s;
        };
        const std::string searchLower = lower(searchBuf);

        for (auto& entity : m_Entities) {
            if (!searchLower.empty() && lower(entity->Tag.Name).find(searchLower) == std::string::npos)
                continue;
            DrawEntityNode(*entity);
        }

        // Click on empty space = deselect
        if (ImGui::IsWindowHovered() && ImGui::IsMouseClicked(ImGuiMouseButton_Left)
            && !ImGui::IsAnyItemHovered())
            DeselectAll();
    }
    ImGui::End();
    ImGui::PopStyleColor();
}

// ─────────────────────────────────────────────────────────────────────────────
//  Single entity row
// ─────────────────────────────────────────────────────────────────────────────

void Editor::DrawEntityNode(SceneEntity& entity)
{
    ImGui::PushID((int)entity.ID);

    // Ícone e cor pelo componente mais significativo
    const char* icon      = ICON_FA_CIRCLE_DOT;
    ImVec4      iconColor = EditorTheme::Color::TypeEmpty;
    if      (entity.HasCamera())           { icon = ICON_FA_CAMERA;      iconColor = EditorTheme::Color::TypeCamera; }
    else if (entity.HasDirectionalLight()) { icon = ICON_FA_SUN;         iconColor = EditorTheme::Color::TypeLight;  }
    else if (entity.HasMeshRenderer())     { icon = ICON_FA_CUBE;        iconColor = EditorTheme::Color::TypeMesh;   }
    else if (entity.HasScript())           { icon = ICON_FA_CODE;        iconColor = EditorTheme::Color::TypeScript; }
    else if (entity.HasAudioSource() || entity.HasAudioListener())
                                           { icon = ICON_FA_VOLUME_HIGH; iconColor = EditorTheme::Color::TypeAudio;  }
    if (!entity.Active) iconColor.w = 0.45f;

    ImGuiTreeNodeFlags flags =
        ImGuiTreeNodeFlags_OpenOnArrow    |
        ImGuiTreeNodeFlags_SpanAvailWidth |
        ImGuiTreeNodeFlags_FramePadding   |
        ImGuiTreeNodeFlags_AllowOverlap;   // deixa o botão de visibilidade receber o clique

    if (entity.Children.empty())
        flags |= ImGuiTreeNodeFlags_Leaf | ImGuiTreeNodeFlags_NoTreePushOnOpen;
    if (entity.Selected)
        flags |= ImGuiTreeNodeFlags_Selected;

    // Rótulo vazio: ícone e nome vêm logo depois, com cores próprias
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, { 4.0f, 4.0f });
    bool open = ImGui::TreeNodeEx("##node", flags, "%s", "");
    ImGui::PopStyleVar();

    if (ImGui::IsItemClicked() && !ImGui::IsItemToggledOpen()) {
        DeselectAll();
        entity.Selected = true;
        m_Selected      = &entity;
    }

    if (ImGui::BeginPopupContextItem("##ctx")) {
        if (ImGui::MenuItem(entity.Active ? ICON_FA_EYE_SLASH "  Deactivate" : ICON_FA_EYE "  Activate"))
            entity.Active = !entity.Active;
        if (ImGui::MenuItem(ICON_FA_CLONE "  Duplicate", "Ctrl+D"))
            m_DuplicatePending = entity.ID;
        if (entity.HasScript() && !entity.Script->scriptPath.empty() &&
            ImGui::MenuItem(ICON_FA_CODE "  Edit Script"))
            OpenScript(entity.Script->scriptPath);
        ImGui::Separator();
        ImGui::PushStyleColor(ImGuiCol_Text, EditorTheme::Color::Error);
        if (ImGui::MenuItem(ICON_FA_TRASH_CAN "  Delete", "Del"))
            m_DeletePending = entity.ID;
        ImGui::PopStyleColor();
        ImGui::EndPopup();
    }

    ImGui::SameLine(0, 0);
    ImGui::TextColored(iconColor, "%s", icon);
    ImGui::SameLine(0, 7);
    ImGui::TextColored(entity.Active ? EditorTheme::Color::TextNormal : EditorTheme::Color::TextDim,
                       "%s", entity.Tag.Name.c_str());

    // Visibilidade, alinhada à direita na mesma linha
    {
        const char* eye  = entity.Active ? ICON_FA_EYE : ICON_FA_EYE_SLASH;
        float visW = ImGui::CalcTextSize(eye).x + ImGui::GetStyle().FramePadding.x * 2.0f;
        ImGui::SameLine();
        const float right = ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x;
        ImGui::SetCursorPosX(std::max(ImGui::GetCursorPosX(), right - visW));
        ImGui::PushStyleColor(ImGuiCol_Button,        { 0.0f, 0.0f, 0.0f, 0.0f });
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, EditorTheme::Color::BgHover);
        ImGui::PushStyleColor(ImGuiCol_Text,
            entity.Active ? EditorTheme::Color::TextDim : EditorTheme::Color::TextDisabled);
        if (ImGui::SmallButton((std::string(eye) + "##vis").c_str()))
            entity.Active = !entity.Active;
        ImGui::PopStyleColor(3);
        ImGui::SetItemTooltip(entity.Active ? "Desativar" : "Ativar");
    }

    if (open && !entity.Children.empty()) {
        for (auto& child : entity.Children)
            DrawEntityNode(*child);
        ImGui::TreePop();
    }

    ImGui::PopID();
}
