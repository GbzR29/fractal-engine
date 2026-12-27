#include "EditorSettings.hpp"
#include "AssetLoader.hpp"
#include "Platform.hpp"
#include "Project.hpp"

#include <nlohmann/json.hpp>
#include <cstdlib>
#include <fstream>

namespace fs = std::filesystem;
using json = nlohmann::json;

const char* ExternalEditorLabel(ExternalEditorKind kind)
{
    switch (kind) {
        case ExternalEditorKind::VSCode:          return "Visual Studio Code";
        case ExternalEditorKind::Cursor:          return "Cursor";
        case ExternalEditorKind::NotepadPlusPlus: return "Notepad++";
        case ExternalEditorKind::SublimeText:     return "Sublime Text";
        case ExternalEditorKind::SystemDefault:   return "Programa padrão do sistema";
        case ExternalEditorKind::Custom:          return "Comando personalizado";
        default:                                  return "?";
    }
}

fs::path EditorSettings::DefaultPath()
{
    // Preferência do usuário, vale para todos os projetos
    return Platform::UserDataDir() / "editor_settings.json";
}

bool EditorSettings::Load(const fs::path& file)
{
    std::ifstream in(file);
    if (!in.is_open()) return false;
    try {
        const json j = json::parse(in);
        const int kind = j.value("externalEditor", (int)ExternalEditor);
        if (kind >= 0 && kind < (int)ExternalEditorKind::COUNT)
            ExternalEditor = (ExternalEditorKind)kind;
        CustomCommand        = j.value("customCommand", CustomCommand);
        PreferExternalEditor = j.value("preferExternalEditor", PreferExternalEditor);
        return true;
    } catch (const std::exception&) {
        return false;   // arquivo corrompido: fica com os padrões
    }
}

bool EditorSettings::Save(const fs::path& file) const
{
    json j;
    j["externalEditor"]       = (int)ExternalEditor;
    j["customCommand"]        = CustomCommand;
    j["preferExternalEditor"] = PreferExternalEditor;

    std::ofstream out(file);
    if (!out.is_open()) return false;
    out << j.dump(2);
    return true;
}

// ─────────────────────────────────────────────────────────────────────────────
//  External editor launch
// ─────────────────────────────────────────────────────────────────────────────

static void ReplaceAll(std::string& s, const std::string& from, const std::string& to)
{
    for (size_t pos = 0; (pos = s.find(from, pos)) != std::string::npos; pos += to.size())
        s.replace(pos, from.size(), to);
}

static std::string Quoted(const fs::path& p)
{
    return "\"" + Platform::ToUtf8(p.lexically_normal().make_preferred()) + "\"";
}

/// Command for an editor whose CLI shim may or may not be on PATH (VS Code, Cursor).
/// The installers put it on PATH by default, but "add to PATH" can be unticked.
static bool FindCliShim(const char* program, const fs::path& userInstallShim, std::string& out)
{
    if (Platform::IsOnPath(program)) { out = program; return true; }
    std::error_code ec;
    if (!userInstallShim.empty() && fs::exists(userInstallShim, ec)) { out = Quoted(userInstallShim); return true; }
    return false;
}

static fs::path LocalAppData()
{
    const char* v = std::getenv("LOCALAPPDATA");
    return v ? fs::path(v) : fs::path();
}

bool OpenInExternalEditor(const EditorSettings& settings, const fs::path& file, int line, std::string* error)
{
    const fs::path absFile = fs::absolute(file);
    const fs::path project = Project::Current() ? Project::Current()->Root
                                                : fs::absolute(AssetLoader::assetsRoot()).parent_path();
    const int      ln      = line > 0 ? line : 1;

    std::string cmd;
    switch (settings.ExternalEditor) {
        case ExternalEditorKind::SystemDefault:
            return Platform::OpenWithDefaultApp(absFile, error);

        case ExternalEditorKind::VSCode:
        case ExternalEditorKind::Cursor: {
            const bool vscode = settings.ExternalEditor == ExternalEditorKind::VSCode;
            const fs::path shim = LocalAppData().empty() ? fs::path() : vscode
                ? LocalAppData() / "Programs" / "Microsoft VS Code" / "bin" / "code.cmd"
                : LocalAppData() / "Programs" / "cursor" / "resources" / "app" / "bin" / "cursor.cmd";
            std::string exe;
            if (!FindCliShim(vscode ? "code" : "cursor", shim, exe)) {
                if (error) *error = std::string(vscode ? "VS Code" : "Cursor") +
                    " não encontrado no PATH. Escolha outro editor em Edit > Preferences.";
                return false;
            }
            // Abre a pasta do projeto junto: o editor ganha o contexto (busca, autocomplete)
            // e reaproveita a janela se ela já estiver aberta.
            cmd = exe + " " + Quoted(project) + " -g " +
                  "\"" + Platform::ToUtf8(absFile.lexically_normal().make_preferred()) + ":" + std::to_string(ln) + "\"";
            break;
        }

        case ExternalEditorKind::NotepadPlusPlus:
            cmd = "\"%ProgramFiles%\\Notepad++\\notepad++.exe\" -n" + std::to_string(ln) + " " + Quoted(absFile);
            break;

        case ExternalEditorKind::SublimeText:
            cmd = "\"%ProgramFiles%\\Sublime Text\\subl.exe\" \"" +
                  Platform::ToUtf8(absFile.lexically_normal().make_preferred()) + ":" + std::to_string(ln) + "\"";
            break;

        case ExternalEditorKind::Custom:
        default:
            cmd = settings.CustomCommand;
            if (cmd.find("{file}") == std::string::npos) {
                if (error) *error = "O comando personalizado precisa conter {file}.";
                return false;
            }
            ReplaceAll(cmd, "{file}",    Platform::ToUtf8(absFile.lexically_normal().make_preferred()));
            ReplaceAll(cmd, "{line}",    std::to_string(ln));
            ReplaceAll(cmd, "{project}", Platform::ToUtf8(project.lexically_normal().make_preferred()));
            break;
    }

    return Platform::RunDetached(cmd, error);
}
