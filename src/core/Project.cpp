#include "Project.hpp"
#include "Platform.hpp"

#include <nlohmann/json.hpp>
#include <algorithm>
#include <cctype>
#include <chrono>
#include <fstream>
#include <optional>

namespace fs = std::filesystem;
using json = nlohmann::json;

namespace
{

constexpr int kFormatVersion = 1;

// Pastas criadas em todo projeto. Shaders e fontes ficam com o engine.
constexpr const char* kAssetFolders[] = { "scenes", "scripts", "models", "textures", "audio" };

std::optional<ProjectInfo> s_Current;

int64_t NowSeconds()
{
    using namespace std::chrono;
    return duration_cast<seconds>(system_clock::now().time_since_epoch()).count();
}

void SetError(std::string* error, std::string msg)
{
    if (error) *error = std::move(msg);
}

bool WriteText(const fs::path& file, const std::string& text)
{
    std::ofstream out(file, std::ios::binary);
    if (!out.is_open()) return false;
    out << text;
    return out.good();
}

bool EnsureAssetFolders(const ProjectInfo& info, std::string* error)
{
    std::error_code ec;
    for (const char* sub : kAssetFolders) {
        fs::create_directories(info.AssetsDir() / sub, ec);
        if (ec) {
            SetError(error, "Não foi possível criar " + Platform::ToUtf8(info.AssetsDir() / sub) +
                            ": " + ec.message());
            return false;
        }
    }
    return true;
}

// Mesmo formato que EditorProject.cpp grava (versão 2)
json StarterScene()
{
    auto entity = [](const char* name, json pos, json rot, json scale) {
        return json{ { "name", name }, { "tag", "Untagged" }, { "active", true },
                     { "transform", { { "position", pos }, { "rotation", rot }, { "scale", scale } } } };
    };

    json camera = entity("Main Camera", { 0.0, 2.0, 6.0 }, { -15.0, 0.0, 0.0 }, { 1.0, 1.0, 1.0 });
    camera["camera"] = { { "fov", 60.0 }, { "near", 0.1 }, { "far", 1000.0 },
                         { "isPrimary", true }, { "isOrtho", false } };

    json light = entity("Directional Light", { 0.0, 5.0, 0.0 }, { 45.0, -30.0, 0.0 }, { 1.0, 1.0, 1.0 });
    light["directionalLight"] = { { "color", { 1.0, 0.95, 0.85 } }, { "intensity", 3.0 } };

    json cube = entity("Cube", { 0.0, 0.5, 0.0 }, { 0.0, 0.0, 0.0 }, { 1.0, 1.0, 1.0 });
    cube["meshRenderer"] = { { "path", "Cube" }, { "primitive", true } };
    cube["script"]       = { { "path", "scripts/rotate.lua" } };

    json floor = entity("Floor", { 0.0, 0.0, 0.0 }, { 0.0, 0.0, 0.0 }, { 10.0, 1.0, 10.0 });
    floor["meshRenderer"] = { { "path", "Plane" }, { "primitive", true } };

    return json{ { "version", 2 }, { "name", "main" },
                 { "entities", json::array({ camera, light, cube, floor }) } };
}

constexpr const char* kRotateScript =
    "-- Gira o objeto em torno do eixo Y. Aperte Play (F5) para ver.\n"
    "-- self.position / self.rotation / self.scale (x, y, z), self.active, self.name\n"
    "-- input.down(\"W\"), input.pressed(\"Space\"), input.mouse_delta(), print(...)\n"
    "\n"
    "local speed = 45  -- graus por segundo\n"
    "\n"
    "function OnStart()\n"
    "    print(self.name .. \" começou a girar\")\n"
    "end\n"
    "\n"
    "function OnUpdate(dt)\n"
    "    self.rotation.y = self.rotation.y + speed * dt\n"
    "end\n";

// Comparação de caminhos para a lista de recentes: no Windows "C:\Jogos" e "c:/jogos/" são a mesma pasta
std::string PathKey(const fs::path& p)
{
    std::error_code ec;
    fs::path abs = fs::absolute(p, ec).lexically_normal();
    std::string key = Platform::ToUtf8(abs.generic_u8string());
    while (key.size() > 1 && key.back() == '/') key.pop_back();
#ifdef _WIN32
    for (char& c : key)
        if ((unsigned char)c < 0x80) c = (char)std::tolower((unsigned char)c);
#endif
    return key;
}

} // namespace

fs::path ProjectInfo::File() const { return Root / Project::kFileName; }

namespace Project
{

bool IsProjectDir(const fs::path& dir)
{
    std::error_code ec;
    return fs::is_regular_file(dir / kFileName, ec);
}

std::string ValidateName(const std::string& name)
{
    if (name.empty())                          return "Dê um nome ao projeto.";
    if (name.find_first_of("<>:\"/\\|?*") != std::string::npos)
        return "O nome não pode ter < > : \" / \\ | ? *";
    if (name.back() == '.' || name.back() == ' ') return "O nome não pode terminar com ponto ou espaço.";
    if (name.front() == ' ')                   return "O nome não pode começar com espaço.";
    for (unsigned char c : name)
        if (c < 0x20) return "O nome tem caracteres inválidos.";

    // Nomes reservados do Windows (CON, PRN, COM1...) não viram pasta
    std::string upper;
    for (unsigned char c : name.substr(0, name.find('.')))
        upper += (char)std::toupper(c);
    static const char* reserved[] = { "CON", "PRN", "AUX", "NUL",
        "COM1", "COM2", "COM3", "COM4", "COM5", "COM6", "COM7", "COM8", "COM9",
        "LPT1", "LPT2", "LPT3", "LPT4", "LPT5", "LPT6", "LPT7", "LPT8", "LPT9" };
    for (const char* r : reserved)
        if (upper == r) return "\"" + name + "\" é um nome reservado do Windows.";
    return {};
}

bool Save(const ProjectInfo& info, std::string* error)
{
    json j;
    // Preserva campos que versões futuras ou o usuário tenham adicionado
    {
        std::ifstream in(info.File());
        if (in.is_open()) {
            try { j = json::parse(in); } catch (const std::exception&) { j = json::object(); }
        }
        if (!j.is_object()) j = json::object();
    }
    j["fractal_project"] = kFormatVersion;
    j["name"]            = info.Name;
    j["lastScene"]       = info.LastScene;

    if (!WriteText(info.File(), j.dump(2) + "\n")) {
        SetError(error, "Não foi possível gravar " + Platform::ToUtf8(info.File()));
        return false;
    }
    return true;
}

bool Create(const fs::path& parentDir, const std::string& name, bool starterScene,
            ProjectInfo& out, std::string* error)
{
    if (const std::string bad = ValidateName(name); !bad.empty()) {
        SetError(error, bad);
        return false;
    }

    std::error_code ec;
    const fs::path root = fs::absolute(parentDir, ec) / Platform::FromUtf8(name);
    if (fs::exists(root, ec) && !fs::is_empty(root, ec)) {
        SetError(error, "A pasta " + Platform::ToUtf8(root) + " já existe e não está vazia.");
        return false;
    }
    fs::create_directories(root, ec);
    if (ec) {
        SetError(error, "Não foi possível criar " + Platform::ToUtf8(root) + ": " + ec.message());
        return false;
    }

    ProjectInfo info;
    info.Name = name;
    info.Root = root;
    if (!EnsureAssetFolders(info, error)) return false;

    if (starterScene) {
        WriteText(info.AssetsDir() / "scripts" / "rotate.lua", kRotateScript);
        if (WriteText(info.AssetsDir() / "scenes" / "main.json", StarterScene().dump(2) + "\n"))
            info.LastScene = "scenes/main.json";
    }

    if (!Save(info, error)) return false;
    out = std::move(info);
    return true;
}

bool Load(const fs::path& dirOrFile, ProjectInfo& out, std::string* error)
{
    std::error_code ec;
    fs::path root = fs::absolute(dirOrFile, ec);
    if (root.filename() == kFileName) root = root.parent_path();

    std::ifstream in(root / kFileName);
    if (!in.is_open()) {
        SetError(error, "Não há " + std::string(kFileName) + " em " + Platform::ToUtf8(root));
        return false;
    }

    ProjectInfo info;
    info.Root = root.lexically_normal();
    if (!info.Root.has_filename()) info.Root = info.Root.parent_path();
    try {
        const json j = json::parse(in);
        info.Name      = j.value("name", std::string());
        info.LastScene = j.value("lastScene", std::string());
    } catch (const std::exception& ex) {
        SetError(error, std::string(kFileName) + " inválido: " + ex.what());
        return false;
    }
    if (info.Name.empty()) info.Name = Platform::ToUtf8(info.Root.filename());

    if (!EnsureAssetFolders(info, error)) return false;
    out = std::move(info);
    return true;
}

bool Import(const fs::path& dir, ProjectInfo& out, std::string* error)
{
    std::error_code ec;
    if (!fs::is_directory(dir, ec)) {
        SetError(error, Platform::ToUtf8(dir) + " não é uma pasta.");
        return false;
    }
    if (IsProjectDir(dir)) return Load(dir, out, error);

    ProjectInfo info;
    info.Root = fs::absolute(dir, ec).lexically_normal();
    if (!info.Root.has_filename()) info.Root = info.Root.parent_path();   // "C:/Jogos/" → "C:/Jogos"
    info.Name = Platform::ToUtf8(info.Root.filename());
    if (info.Name.empty()) info.Name = "Projeto";

    if (!EnsureAssetFolders(info, error)) return false;
    if (!Save(info, error)) return false;
    out = std::move(info);
    return true;
}

void SetCurrent(const ProjectInfo& info) { s_Current = info; }
void ClearCurrent()                      { s_Current.reset(); }
const ProjectInfo* Current()             { return s_Current ? &*s_Current : nullptr; }

void RememberScene(const fs::path& scenePath)
{
    if (!s_Current) return;

    std::error_code ec;
    const fs::path abs = fs::absolute(scenePath, ec).lexically_normal();
    const fs::path rel = abs.lexically_relative(s_Current->AssetsDir().lexically_normal());
    const bool inside  = !rel.empty() && *rel.begin() != "..";
    const std::string stored = Platform::ToUtf8((inside ? rel : abs).generic_u8string());

    if (stored == s_Current->LastScene) return;
    s_Current->LastScene = stored;
    Save(*s_Current);
}

} // namespace Project

// ─────────────────────────────────────────────────────────────────────────────
//  ProjectRegistry
// ─────────────────────────────────────────────────────────────────────────────

static fs::path RegistryFile() { return Platform::UserDataDir() / "projects.json"; }

void ProjectRegistry::Load()
{
    m_Entries.clear();
    std::ifstream in(RegistryFile());
    if (!in.is_open()) return;
    try {
        const json j = json::parse(in);
        for (const auto& e : j.value("projects", json::array())) {
            Entry entry;
            entry.Name       = e.value("name", std::string());
            entry.Path       = Platform::FromUtf8(e.value("path", std::string()));
            entry.LastOpened = e.value("lastOpened", int64_t{ 0 });
            if (!entry.Path.empty()) m_Entries.push_back(std::move(entry));
        }
        NewProjectLocation = Platform::FromUtf8(j.value("newProjectLocation", std::string()));
    } catch (const std::exception&) {
        m_Entries.clear();   // arquivo corrompido: começa do zero em vez de travar a tela
    }
    std::stable_sort(m_Entries.begin(), m_Entries.end(),
                     [](const Entry& a, const Entry& b) { return a.LastOpened > b.LastOpened; });
}

bool ProjectRegistry::Save() const
{
    json list = json::array();
    for (const auto& e : m_Entries)
        list.push_back({ { "name", e.Name }, { "path", Platform::ToUtf8(e.Path) },
                         { "lastOpened", e.LastOpened } });
    const json j = { { "projects", list },
                     { "newProjectLocation", Platform::ToUtf8(NewProjectLocation) } };
    return WriteText(RegistryFile(), j.dump(2) + "\n");
}

void ProjectRegistry::Touch(const ProjectInfo& info)
{
    Remove(info.Root);
    m_Entries.insert(m_Entries.begin(), Entry{ info.Name, info.Root, NowSeconds() });
}

void ProjectRegistry::Remove(const fs::path& path)
{
    const std::string key = PathKey(path);
    std::erase_if(m_Entries, [&](const Entry& e) { return PathKey(e.Path) == key; });
}
