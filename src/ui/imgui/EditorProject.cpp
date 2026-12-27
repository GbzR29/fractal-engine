/**
 * @file EditorProject.cpp
 * @brief Scene save / load / new operations and their UI dialogs.
 *
 * Scenes are stored as JSON files under the project's assets/scenes/.
 * Format version 2 stores every component. Version 1 files (flat px/py/pz
 * transforms, meshRenderer as a bare path string) still load.
 * The same serializer backs the Play-mode snapshot (SerializeScene / DeserializeScene).
 */

#include "Editor.hpp"
#include "AssetLoader.hpp"
#include "Model.hpp"
#include "Platform.hpp"
#include "PrimitiveMesh.hpp"
#include "Project.hpp"
#include <imgui.h>
#include <fstream>
#include <filesystem>
#include <cstring>
#include <unordered_map>
#include <nlohmann/json.hpp>

using json = nlohmann::json;

// ─────────────────────────────────────────────────────────────────────────────
//  JSON helpers
// ─────────────────────────────────────────────────────────────────────────────

static json Vec3ToJson(const glm::vec3& v) { return json::array({ v.x, v.y, v.z }); }

static glm::vec3 JsonToVec3(const json& j, const glm::vec3& fallback)
{
    if (!j.is_array() || j.size() != 3) return fallback;
    return { j[0].get<float>(), j[1].get<float>(), j[2].get<float>() };
}

static json SerializeEntity(const SceneEntity& e)
{
    json ej;
    ej["id"]     = e.ID;
    ej["name"]   = e.Tag.Name;
    ej["tag"]    = e.Tag.Tag;
    ej["active"] = e.Active;
    ej["transform"] = {
        { "position", Vec3ToJson(e.Transform.Position) },
        { "rotation", Vec3ToJson(e.Transform.Rotation) },
        { "scale",    Vec3ToJson(e.Transform.Scale)    },
    };

    if (e.HasCamera()) {
        const auto& c = *e.Camera;
        ej["camera"] = { { "fov", c.FOV }, { "near", c.Near }, { "far", c.Far },
                         { "isPrimary", c.IsPrimary }, { "isOrtho", c.IsOrthographic } };
    }
    if (e.HasMeshRenderer()) {
        ej["meshRenderer"] = { { "path",      e.MeshRenderer->modelPath   },
                               { "primitive", e.MeshRenderer->isPrimitive } };
    }
    if (e.HasDirectionalLight()) {
        ej["directionalLight"] = { { "color",     Vec3ToJson(e.DirectionalLight->Color) },
                                   { "intensity", e.DirectionalLight->Intensity } };
    }
    if (e.HasScript())
        ej["script"] = { { "path", e.Script->scriptPath } };
    if (e.HasAudioListener()) {
        const auto& al = *e.AudioListener;
        ej["audioListener"] = { { "enabled", al.Enabled }, { "volume", al.Volume }, { "muted", al.Muted } };
    }
    if (e.HasAudioSource()) {
        const auto& as = *e.AudioSource;
        ej["audioSource"] = { { "path", as.soundPath }, { "volume", as.Volume }, { "pitch", as.Pitch },
                              { "range", as.Range }, { "loop", as.Loop },
                              { "playOnStart", as.PlayOnStart }, { "is3D", as.Is3D } };
    }
    return ej;
}

static std::unique_ptr<SceneEntity> DeserializeEntity(const json& ej, std::vector<std::string>& warnings)
{
    auto has = [](const json& j, const char* key) {
        return j.contains(key) && !j[key].is_null();
    };

    auto e = std::make_unique<SceneEntity>(ej.value("name", std::string("Entity")));
    e->Tag.Tag = ej.value("tag", std::string("Untagged"));
    e->Active  = ej.value("active", true);

    const json& tr = ej.at("transform");
    if (tr.contains("position")) {
        e->Transform.Position = JsonToVec3(tr.value("position", json()), glm::vec3(0.0f));
        e->Transform.Rotation = JsonToVec3(tr.value("rotation", json()), glm::vec3(0.0f));
        e->Transform.Scale    = JsonToVec3(tr.value("scale",    json()), glm::vec3(1.0f));
    } else {   // formato v1: px/py/pz...
        e->Transform.Position = { tr.value("px", 0.0f), tr.value("py", 0.0f), tr.value("pz", 0.0f) };
        e->Transform.Rotation = { tr.value("rx", 0.0f), tr.value("ry", 0.0f), tr.value("rz", 0.0f) };
        e->Transform.Scale    = { tr.value("sx", 1.0f), tr.value("sy", 1.0f), tr.value("sz", 1.0f) };
    }

    if (has(ej, "camera")) {
        const auto& cam = ej["camera"];
        e->Camera = std::make_unique<CameraComponent>();
        e->Camera->FOV            = cam.value("fov",       60.0f);
        e->Camera->Near           = cam.value("near",       0.1f);
        e->Camera->Far            = cam.value("far",     1000.0f);
        e->Camera->IsPrimary      = cam.value("isPrimary", true);
        e->Camera->IsOrthographic = cam.value("isOrtho",  false);
    }

    if (has(ej, "meshRenderer")) {
        const auto& mj = ej["meshRenderer"];
        e->MeshRenderer = std::make_unique<MeshRendererComponent>();
        // v1 gravava só o caminho, como string
        auto& mr = *e->MeshRenderer;
        mr.modelPath   = mj.is_string() ? mj.get<std::string>() : mj.value("path", std::string());
        mr.isPrimitive = mj.is_object() ? mj.value("primitive", false) : false;

        if (auto prim = PrimitiveMesh::byName(mr.modelPath)) {
            mr.model       = prim;
            mr.isPrimitive = true;
        } else if (!mr.modelPath.empty()) {
            mr.model = AssetLoader::loadModel(mr.modelPath);
            if (!mr.model) warnings.push_back("Model not found: " + mr.modelPath);
        }
    }

    if (has(ej, "directionalLight")) {
        const auto& lj = ej["directionalLight"];
        e->DirectionalLight = std::make_unique<DirectionalLightComponent>();
        e->DirectionalLight->Color     = JsonToVec3(lj.value("color", json()), e->DirectionalLight->Color);
        e->DirectionalLight->Intensity = lj.value("intensity", e->DirectionalLight->Intensity);
    }

    if (has(ej, "script")) {
        e->Script = std::make_unique<ScriptComponent>();
        e->Script->scriptPath = ej["script"].value("path", std::string());
    }

    if (has(ej, "audioListener")) {
        const auto& aj = ej["audioListener"];
        e->AudioListener = std::make_unique<AudioListenerComponent>();
        e->AudioListener->Enabled = aj.value("enabled", true);
        e->AudioListener->Volume  = aj.value("volume",  1.0f);
        e->AudioListener->Muted   = aj.value("muted",   false);
    }

    if (has(ej, "audioSource")) {
        const auto& aj = ej["audioSource"];
        e->AudioSource = std::make_unique<AudioSourceComponent>();
        auto& as = *e->AudioSource;
        as.soundPath   = aj.value("path",        std::string());
        as.Volume      = aj.value("volume",      1.0f);
        as.Pitch       = aj.value("pitch",       1.0f);
        as.Range       = aj.value("range",       50.0f);
        as.Loop        = aj.value("loop",        false);
        as.PlayOnStart = aj.value("playOnStart", false);
        as.Is3D        = aj.value("is3D",        true);
    }

    return e;
}

static json SceneToJson(const std::vector<std::unique_ptr<SceneEntity>>& entities, const std::string& name)
{
    json root;
    root["version"]  = 2;
    root["name"]     = name;
    root["entities"] = json::array();
    for (const auto& e : entities)
        root["entities"].push_back(SerializeEntity(*e));
    return root;
}

// ─────────────────────────────────────────────────────────────────────────────
//  In-memory snapshot (Play mode)
// ─────────────────────────────────────────────────────────────────────────────

std::string Editor::SerializeScene() const
{
    return SceneToJson(m_Entities, m_ProjectName).dump();
}

bool Editor::DeserializeScene(const std::string& text, bool keepIds)
{
    try {
        const json root = json::parse(text);
        std::vector<std::string> warnings;
        std::vector<std::unique_ptr<SceneEntity>> entities;
        for (const auto& ej : root.at("entities")) {
            auto e = DeserializeEntity(ej, warnings);
            if (keepIds && ej.contains("id"))
                e->ID = ej["id"].get<uint32_t>();
            entities.push_back(std::move(e));
        }

        // O estado do script (carregado/erro) não está no JSON: copia da entidade antiga
        if (keepIds) {
            std::unordered_map<uint32_t, const SceneEntity*> old;
            for (const auto& e : m_Entities) old[e->ID] = e.get();
            for (auto& e : entities) {
                auto it = old.find(e->ID);
                if (it == old.end() || !e->HasScript() || !it->second->HasScript()) continue;
                e->Script->loaded    = it->second->Script->loaded;
                e->Script->lastError = it->second->Script->lastError;
            }
        }

        const uint32_t selectedId = (keepIds && m_Selected) ? m_Selected->ID : 0;
        m_Entities = std::move(entities);
        m_Selected = nullptr;
        for (auto& e : m_Entities) {
            e->Selected = (selectedId != 0 && e->ID == selectedId);
            if (e->Selected) m_Selected = e.get();
        }
        if (!keepIds) m_UndoStack.clear();

        for (const auto& w : warnings) Log(LogLevel::Warning, w);
        return true;
    } catch (const std::exception& ex) {
        Log(LogLevel::Error, std::string("Scene restore error: ") + ex.what());
        return false;
    }
}

// ─────────────────────────────────────────────────────────────────────────────
//  Scene lifecycle
// ─────────────────────────────────────────────────────────────────────────────

void Editor::NewProject()
{
    if (m_Playing) TogglePlay();
    m_Entities.clear();
    m_UndoStack.clear();
    m_Selected    = nullptr;
    m_ProjectPath = "";
    m_ProjectName = "Untitled";
    MarkSceneClean();
    Log(LogLevel::Info, "New scene created.");
}

bool Editor::SaveProject(const std::string& path)
{
    // Salvar durante o Play gravaria o estado alterado pelos scripts
    if (m_Playing) {
        Log(LogLevel::Warning, "Stop Play mode before saving.");
        return false;
    }

    try {
        const std::filesystem::path file = Platform::FromUtf8(path);
        const std::string name = Platform::ToUtf8(file.stem());
        const json root = SceneToJson(m_Entities, name);

        std::filesystem::create_directories(file.parent_path());

        std::ofstream out(file);
        if (!out.is_open()) {
            Log(LogLevel::Error, "Failed to save: " + path);
            return false;
        }
        out << root.dump(2);
        out.close();
        if (!out) {
            Log(LogLevel::Error, "Failed to write: " + path);
            return false;
        }
        m_ProjectPath = path;
        m_ProjectName = name;
        MarkSceneClean();
        Project::RememberScene(file);
        Log(LogLevel::Success, "Scene saved: " + path);
        return true;
    } catch (const std::exception& ex) {
        Log(LogLevel::Error, std::string("Save error: ") + ex.what());
        return false;
    }
}

bool Editor::LoadProject(const std::string& path)
{
    try {
        std::ifstream file(Platform::FromUtf8(path));
        if (!file.is_open()) {
            Log(LogLevel::Error, "File not found: " + path);
            return false;
        }

        // Parse completo antes de tocar na cena: um JSON inválido não apaga o que está aberto
        json root = json::parse(file);
        root.at("entities");   // lança se o arquivo não for uma cena

        if (m_Playing) TogglePlay();
        if (!DeserializeScene(root.dump(), false)) return false;

        m_ProjectName = root.value("name", "Untitled");
        m_ProjectPath = path;
        MarkSceneClean();
        Project::RememberScene(Platform::FromUtf8(path));
        Log(LogLevel::Success, "Scene loaded: " + path +
            " (" + std::to_string(m_Entities.size()) + " entities)");
        return true;
    } catch (const std::exception& ex) {
        Log(LogLevel::Error, std::string("Load error: ") + ex.what());
        return false;
    }
}

// ─────────────────────────────────────────────────────────────────────────────
//  Project dialogs (New / Save / Open)
// ─────────────────────────────────────────────────────────────────────────────

void Editor::DrawProjectDialog()
{
    if (m_NewProjectConfirm) {
        ImGui::OpenPopup("ConfirmNewProject");
        m_NewProjectConfirm = false;
    }

    ImGui::SetNextWindowSize({ 320, 0 }, ImGuiCond_Always);
    if (ImGui::BeginPopupModal("ConfirmNewProject", nullptr,
            ImGuiWindowFlags_AlwaysAutoResize))
    {
        ImGui::PushStyleColor(ImGuiCol_Text, EditorTheme::Color::Warning);
        ImGui::Text("New scene");
        ImGui::PopStyleColor();
        ImGui::Separator();
        ImGui::Spacing();
        ImGui::PushStyleColor(ImGuiCol_Text, EditorTheme::Color::TextDim);
        ImGui::TextWrapped("Create a new scene? Unsaved changes will be lost.");
        ImGui::PopStyleColor();
        ImGui::Spacing();
        ImGui::Separator();

        ImGui::PushStyleColor(ImGuiCol_Button,        EditorTheme::Color::Warning);
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4{ 0.9f, 0.7f, 0.1f, 1.0f });
        if (ImGui::Button("Confirm", { 100, 0 })) {
            NewProject();
            ImGui::CloseCurrentPopup();
        }
        ImGui::PopStyleColor(2);
        ImGui::SameLine();
        ImGui::PushStyleColor(ImGuiCol_Button,        EditorTheme::Color::BgPanel);
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, EditorTheme::Color::BgHover);
        if (ImGui::Button("Cancel", { 100, 0 }))
            ImGui::CloseCurrentPopup();
        ImGui::PopStyleColor(2);

        ImGui::EndPopup();
    }

    if (m_ProjectDialog != ProjectDialogMode::None) {
        const char* title = (m_ProjectDialog == ProjectDialogMode::Save)
            ? "Save Scene" : "Open Scene";
        ImGui::OpenPopup(title);
    }

    auto drawDialog = [&](const char* title, bool isSave) {
        ImGui::SetNextWindowSize({ 480, 0 }, ImGuiCond_Always);
        if (ImGui::BeginPopupModal(title, nullptr,
                ImGuiWindowFlags_AlwaysAutoResize))
        {
            m_ProjectDialog = ProjectDialogMode::None;

            ImGui::PushStyleColor(ImGuiCol_Text, EditorTheme::Color::Accent);
            ImGui::Text("%s", title);
            ImGui::PopStyleColor();
            ImGui::Separator();
            ImGui::Spacing();

            ImGui::PushStyleColor(ImGuiCol_Text, EditorTheme::Color::TextDim);
            ImGui::TextWrapped("Scene files live in assets/scenes/");
            ImGui::TextWrapped("Example: assets/scenes/my_scene.json");
            ImGui::PopStyleColor();
            ImGui::Spacing();

            ImGui::PushStyleColor(ImGuiCol_FrameBg, EditorTheme::Color::BgInput);
            ImGui::SetNextItemWidth(-1.0f);
            ImGui::InputText("##projFile", m_ProjectFileBuf,
                sizeof(m_ProjectFileBuf));
            ImGui::PopStyleColor();
            ImGui::Spacing();
            ImGui::Separator();

            ImGui::PushStyleColor(ImGuiCol_Button,        EditorTheme::Color::Accent);
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, EditorTheme::Color::AccentHover);
            const char* btnLabel = isSave ? "Save" : "Open";
            if (ImGui::Button(btnLabel, { 100, 0 }) && m_ProjectFileBuf[0] != '\0') {
                std::string p(m_ProjectFileBuf);
                if (!Platform::FromUtf8(p).is_absolute())
                    p = Platform::ToUtf8(AssetLoader::assetsRoot() / Platform::FromUtf8(p));
                if (isSave) SaveProject(p);
                else        LoadProject(p);
                ImGui::CloseCurrentPopup();
            }
            ImGui::PopStyleColor(2);

            ImGui::SameLine();
            ImGui::PushStyleColor(ImGuiCol_Button,        EditorTheme::Color::BgPanel);
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, EditorTheme::Color::BgHover);
            if (ImGui::Button("Cancel", { 100, 0 }))
                ImGui::CloseCurrentPopup();
            ImGui::PopStyleColor(2);

            ImGui::EndPopup();
        }
    };

    drawDialog("Save Scene", true);
    drawDialog("Open Scene", false);
}
