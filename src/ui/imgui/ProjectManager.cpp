#include "ProjectManager.hpp"
#include "EditorIcons.hpp"
#include "EditorTheme.hpp"
#include "Platform.hpp"

#include <imgui.h>
#include <algorithm>
#include <cctype>
#include <cfloat>
#include <cstdint>
#include <cstdio>
#include <ctime>

#ifndef FE_VERSION_STRING
#define FE_VERSION_STRING "dev"
#endif

namespace fs = std::filesystem;
namespace Col = EditorTheme::Color;

namespace
{

ImU32 U32(const ImVec4& c) { return ImGui::ColorConvertFloat4ToU32(c); }

void CopyTo(char* buf, size_t size, const std::string& text)
{
    std::snprintf(buf, size, "%s", text.c_str());
}

bool ContainsNoCase(const std::string& text, const char* needle)
{
    auto lower = [](unsigned char c) { return c < 0x80 ? (char)std::tolower(c) : (char)c; };
    std::string a, b(needle);
    for (unsigned char c : text) a += lower(c);
    for (char& c : b) c = lower((unsigned char)c);
    return a.find(b) != std::string::npos;
}

std::string RelativeTime(int64_t when)
{
    if (when <= 0) return "nunca aberto";
    const int64_t d = std::max<int64_t>(0, (int64_t)std::time(nullptr) - when);
    if (d < 60)    return "agora há pouco";
    if (d < 3600)  return "há " + std::to_string(d / 60) + " min";
    if (d < 86400) return "há " + std::to_string(d / 3600) + " h";
    const int64_t days = d / 86400;
    if (days == 1) return "ontem";
    if (days < 30) return "há " + std::to_string(days) + " dias";

    const std::time_t t = (std::time_t)when;
    char buf[32] = {};
    if (const std::tm* tm = std::localtime(&t))
        std::strftime(buf, sizeof(buf), "%d/%m/%Y", tm);
    return buf;
}

ImFont* BoldFont() { return EditorTheme::Fonts().Bold ? EditorTheme::Fonts().Bold : ImGui::GetFont(); }

void PushAccentButton()
{
    ImGui::PushStyleColor(ImGuiCol_Button,        Col::Accent);
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, Col::AccentHover);
    ImGui::PushStyleColor(ImGuiCol_ButtonActive,  Col::AccentActive);
}

void PopAccentButton() { ImGui::PopStyleColor(3); }

bool AnyPopupOpen() { return ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId); }

} // namespace

ProjectManager::ProjectManager() { Reload(); }

void ProjectManager::Reload()
{
    m_Registry.Load();
    // Stat de cada pasta uma vez aqui, não a cada frame: no Google Drive cada um custa caro
    m_Missing.clear();
    for (const auto& e : m_Registry.Entries())
        m_Missing.push_back(!Project::IsProjectDir(e.Path));
    if (m_Selected >= (int)m_Registry.Entries().size()) m_Selected = -1;
}

void ProjectManager::MarkOpened(const ProjectInfo& info)
{
    m_Registry.Touch(info);
    m_Registry.Save();
    Reload();
    m_Selected = 0;
}

void ProjectManager::ShowError(const std::string& message)
{
    m_Error          = message;
    m_OpenErrorModal = true;
}

// ─────────────────────────────────────────────────────────────────────────────
//  Tela
// ─────────────────────────────────────────────────────────────────────────────

bool ProjectManager::Draw(ProjectInfo& chosen)
{
    ImGuiViewport* vp = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(vp->WorkPos);
    ImGui::SetNextWindowSize(vp->WorkSize);
    ImGui::SetNextWindowViewport(vp->ID);

    const ImGuiWindowFlags flags =
        ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
        ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_NoDocking;

    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding,    { 40.0f, 28.0f });
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding,   0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    ImGui::PushStyleColor(ImGuiCol_WindowBg, Col::BgDeep);
    ImGui::Begin("##ProjectManager", nullptr, flags);
    ImGui::PopStyleColor();
    ImGui::PopStyleVar(3);

    bool picked = false;
    DrawHeader();
    picked |= DrawToolbar(chosen);
    picked |= DrawList(chosen);
    picked |= DrawFooter(chosen);

    picked |= DrawNewProjectModal(chosen);
    picked |= DrawImportModal(chosen);
    picked |= DrawPathModal(chosen);
    DrawErrorModal();

    ImGui::End();
    return picked;
}

void ProjectManager::DrawHeader()
{
    ImGui::PushFont(BoldFont(), 28.0f);
    ImGui::TextColored(Col::Accent, ICON_FA_CUBES "  FRACTAL");
    ImGui::SameLine(0.0f, 10.0f);
    ImGui::TextColored(Col::TextBright, "ENGINE");
    ImGui::PopFont();

    const char* version = "v" FE_VERSION_STRING;
    ImGui::SameLine();
    const float w = ImGui::CalcTextSize(version).x;
    ImGui::SetCursorPosX(ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x - w);
    ImGui::TextColored(Col::TextDim, "%s", version);

    ImGui::TextColored(Col::TextDim, "Crie um projeto novo ou abra um que já existe.");
    ImGui::Dummy({ 0.0f, 14.0f });
}

bool ProjectManager::DrawToolbar(ProjectInfo& chosen)
{
    bool picked = false;
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, { 14.0f, 8.0f });

    PushAccentButton();
    if (ImGui::Button(ICON_FA_PLUS "  Novo projeto")) BeginNewProject();
    PopAccentButton();

    ImGui::SameLine();
    if (ImGui::Button(ICON_FA_FOLDER_OPEN "  Abrir pasta...")) picked = BrowseForProject(chosen);
    ImGui::SetItemTooltip("Escolha a pasta de um projeto.\nUma pasta sem project.fractal pode ser importada.");

    const float filterW = 280.0f;
    ImGui::SameLine();
    ImGui::SetCursorPosX(ImGui::GetCursorPosX() + std::max(0.0f, ImGui::GetContentRegionAvail().x - filterW));
    ImGui::SetNextItemWidth(filterW);
    ImGui::PushStyleColor(ImGuiCol_FrameBg, Col::BgInput);
    ImGui::InputTextWithHint("##filter", ICON_FA_MAGNIFYING_GLASS "  Filtrar projetos", m_Filter, sizeof(m_Filter));
    ImGui::PopStyleColor();

    ImGui::PopStyleVar();
    ImGui::Dummy({ 0.0f, 6.0f });
    return picked;
}

bool ProjectManager::DrawList(ProjectInfo& chosen)
{
    bool picked = false;
    const auto& entries = m_Registry.Entries();
    const float footerH = ImGui::GetFrameHeight() + 34.0f;

    ImGui::PushStyleColor(ImGuiCol_ChildBg, Col::BgBase);
    ImGui::PushStyleColor(ImGuiCol_Border,  Col::Border);
    ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 6.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, { 6.0f, 6.0f });
    ImGui::BeginChild("##projects", { 0.0f, -footerH }, ImGuiChildFlags_Borders | ImGuiChildFlags_AlwaysUseWindowPadding);
    ImGui::PopStyleVar(2);

    if (entries.empty()) {
        // Estado vazio: primeira execução
        const ImVec2 avail = ImGui::GetContentRegionAvail();
        const char* title = "Nenhum projeto ainda";
        const char* hint  = "Um projeto é uma pasta com as cenas, scripts, modelos e texturas do seu jogo.";
        ImGui::SetCursorPosY(ImGui::GetCursorPosY() + avail.y * 0.30f);

        ImGui::PushFont(nullptr, 48.0f);
        const float iw = ImGui::CalcTextSize(ICON_FA_FOLDER_PLUS).x;
        ImGui::SetCursorPosX((avail.x - iw) * 0.5f);
        ImGui::TextColored(Col::TextDisabled, ICON_FA_FOLDER_PLUS);
        ImGui::PopFont();

        ImGui::PushFont(BoldFont(), 0.0f);
        ImGui::SetCursorPosX((avail.x - ImGui::CalcTextSize(title).x) * 0.5f);
        ImGui::TextUnformatted(title);
        ImGui::PopFont();
        ImGui::SetCursorPosX((avail.x - ImGui::CalcTextSize(hint).x) * 0.5f);
        ImGui::TextColored(Col::TextDim, "%s", hint);

        ImGui::Dummy({ 0.0f, 10.0f });
        const char* btn = ICON_FA_PLUS "  Criar o primeiro projeto";
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, { 16.0f, 9.0f });
        const float bw = ImGui::CalcTextSize(btn).x + 32.0f;
        ImGui::SetCursorPosX((avail.x - bw) * 0.5f);
        PushAccentButton();
        if (ImGui::Button(btn)) BeginNewProject();
        PopAccentButton();
        ImGui::PopStyleVar();
    }

    const float fontSize = ImGui::GetFontSize();
    const float nameSize = fontSize * 1.15f;
    const float rowH     = nameSize + fontSize + 26.0f;
    const float pad      = 14.0f;
    const float iconSize = 26.0f;
    ImFont* font = ImGui::GetFont();
    ImFont* bold = BoldFont();

    int    shown       = 0;
    size_t removeIndex = SIZE_MAX;
    for (size_t i = 0; i < entries.size(); ++i) {
        const auto& e = entries[i];
        const std::string path = Platform::ToUtf8(e.Path.lexically_normal().make_preferred());
        if (m_Filter[0] && !ContainsNoCase(e.Name, m_Filter) && !ContainsNoCase(path, m_Filter))
            continue;
        ++shown;

        const bool missing  = i < m_Missing.size() && m_Missing[i];
        const bool selected = m_Selected == (int)i;

        ImGui::PushID((int)i);
        const ImVec2 p0 = ImGui::GetCursorScreenPos();
        const float  w  = ImGui::GetContentRegionAvail().x;

        ImGui::PushStyleColor(ImGuiCol_Header,        Col::AccentDim);
        ImGui::PushStyleColor(ImGuiCol_HeaderHovered, Col::BgHover);
        ImGui::PushStyleColor(ImGuiCol_HeaderActive,  Col::BgActive);
        if (ImGui::Selectable("##row", selected, ImGuiSelectableFlags_AllowDoubleClick, { w, rowH })) {
            m_Selected = (int)i;
            if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left) && !missing)
                picked = OpenEntry(i, chosen);
        }
        ImGui::PopStyleColor(3);

        if (ImGui::BeginPopupContextItem("##rowMenu")) {
            m_Selected = (int)i;
            if (ImGui::MenuItem(ICON_FA_ARROW_RIGHT_TO_BRACKET "  Abrir", nullptr, false, !missing))
                picked = OpenEntry(i, chosen);
            if (ImGui::MenuItem(ICON_FA_FOLDER "  Mostrar no Explorer", nullptr, false, !missing))
                Platform::OpenWithDefaultApp(e.Path);
            ImGui::Separator();
            if (ImGui::MenuItem(ICON_FA_TRASH_CAN "  Remover da lista"))
                removeIndex = i;   // depois do laço: remover agora invalida "entries"
            ImGui::EndPopup();
        }

        // Conteúdo desenhado por cima do Selectable, que só dá a área clicável
        ImDrawList* dl = ImGui::GetWindowDrawList();
        const char* icon = missing ? ICON_FA_TRIANGLE_EXCLAMATION : ICON_FA_CUBE;
        dl->AddText(font, iconSize, { p0.x + pad, p0.y + (rowH - iconSize) * 0.5f },
                    U32(missing ? Col::Warning : Col::Accent), icon);

        const std::string when = RelativeTime(e.LastOpened);
        const ImVec2 whenSz = font->CalcTextSizeA(fontSize, FLT_MAX, 0.0f, when.c_str());
        const float  textX  = p0.x + pad + iconSize + 16.0f;
        const float  textR  = p0.x + w - pad - whenSz.x - 16.0f;
        const float  top    = p0.y + 10.0f;

        const ImVec4 clipName(textX, p0.y, textR, p0.y + rowH);
        dl->AddText(bold, nameSize, { textX, top }, U32(missing ? Col::TextDim : Col::TextBright),
                    e.Name.c_str(), nullptr, 0.0f, &clipName);

        const std::string sub = missing ? "Pasta não encontrada: " + path : path;
        const ImVec4 clipPath(textX, p0.y, p0.x + w - pad, p0.y + rowH);
        dl->AddText(font, fontSize, { textX, top + nameSize + 4.0f }, U32(missing ? Col::Error : Col::TextDim),
                    sub.c_str(), nullptr, 0.0f, &clipPath);

        dl->AddText(font, fontSize, { p0.x + w - pad - whenSz.x, top + (nameSize - fontSize) * 0.5f },
                    U32(Col::TextDim), when.c_str());

        ImGui::PopID();
    }

    if (!entries.empty() && shown == 0)
        ImGui::TextColored(Col::TextDim, "Nenhum projeto com \"%s\".", m_Filter);

    ImGui::EndChild();
    if (removeIndex != SIZE_MAX) RemoveEntry(removeIndex);
    ImGui::PopStyleColor(2);
    return picked;
}

bool ProjectManager::DrawFooter(ProjectInfo& chosen)
{
    bool picked = false;
    const auto& entries = m_Registry.Entries();
    const bool has     = m_Selected >= 0 && m_Selected < (int)entries.size();
    const bool missing = has && (size_t)m_Selected < m_Missing.size() && m_Missing[m_Selected];

    ImGui::Dummy({ 0.0f, 4.0f });
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, { 14.0f, 7.0f });

    ImGui::BeginDisabled(!has || missing);
    PushAccentButton();
    if (ImGui::Button(ICON_FA_ARROW_RIGHT_TO_BRACKET "  Abrir")) picked = OpenEntry((size_t)m_Selected, chosen);
    PopAccentButton();
    ImGui::SameLine();
    if (ImGui::Button(ICON_FA_FOLDER "  Mostrar no Explorer")) Platform::OpenWithDefaultApp(entries[m_Selected].Path);
    ImGui::EndDisabled();

    ImGui::SameLine();
    ImGui::BeginDisabled(!has);
    if (ImGui::Button(ICON_FA_TRASH_CAN "  Remover da lista")) RemoveEntry((size_t)m_Selected);
    ImGui::SetItemTooltip("Tira o projeto desta lista. Nenhum arquivo é apagado.");
    ImGui::EndDisabled();

    ImGui::PopStyleVar();

    if (!entries.empty()) {
        char count[48];
        std::snprintf(count, sizeof(count), "%d projeto%s", (int)entries.size(), entries.size() == 1 ? "" : "s");
        ImGui::SameLine();
        const float w = ImGui::CalcTextSize(count).x;
        ImGui::SetCursorPosX(ImGui::GetCursorPosX() + std::max(0.0f, ImGui::GetContentRegionAvail().x - w));
        ImGui::AlignTextToFramePadding();
        ImGui::TextColored(Col::TextDim, "%s", count);
    }

    // Enter abre o selecionado (fora de campos de texto e modais)
    if (has && !missing && !picked && !ImGui::GetIO().WantTextInput && !AnyPopupOpen() &&
        ImGui::IsKeyPressed(ImGuiKey_Enter, false))
        picked = OpenEntry((size_t)m_Selected, chosen);

    return picked;
}

// ─────────────────────────────────────────────────────────────────────────────
//  Ações
// ─────────────────────────────────────────────────────────────────────────────

bool ProjectManager::OpenEntry(size_t index, ProjectInfo& chosen)
{
    const auto& entries = m_Registry.Entries();
    if (index >= entries.size()) return false;

    std::string err;
    ProjectInfo info;
    if (!Project::Load(entries[index].Path, info, &err)) {
        if (index < m_Missing.size()) m_Missing[index] = !Project::IsProjectDir(entries[index].Path);
        ShowError(err);
        return false;
    }
    chosen = std::move(info);
    return true;
}

void ProjectManager::RemoveEntry(size_t index)
{
    const auto& entries = m_Registry.Entries();
    if (index >= entries.size()) return;
    m_Registry.Remove(entries[index].Path);
    m_Registry.Save();
    m_Selected = -1;
    Reload();
}

bool ProjectManager::BrowseForProject(ProjectInfo& chosen)
{
    if (!Platform::HasNativeDialogs()) {
        m_PathBuf[0]    = '\0';
        m_OpenPathModal = true;
        return false;
    }

    fs::path start = m_Registry.NewProjectLocation;
    if (!m_Registry.Entries().empty()) start = m_Registry.Entries().front().Path.parent_path();
    if (start.empty()) start = Platform::DocumentsDir();

    const fs::path dir = Platform::PickFolder("Abrir projeto", start);
    return TryOpen(dir, chosen);
}

bool ProjectManager::TryOpen(const fs::path& dir, ProjectInfo& chosen)
{
    if (dir.empty()) return false;

    fs::path d = dir;
    if (d.filename() == Project::kFileName) d = d.parent_path();

    std::error_code ec;
    if (!fs::is_directory(d, ec)) {
        ShowError("Pasta não encontrada: " + Platform::ToUtf8(d));
        return false;
    }

    if (!Project::IsProjectDir(d)) {
        m_ImportDir       = d;
        m_OpenImportModal = true;
        return false;
    }

    std::string err;
    ProjectInfo info;
    if (!Project::Load(d, info, &err)) {
        ShowError(err);
        return false;
    }
    chosen = std::move(info);
    return true;
}

void ProjectManager::BeginNewProject()
{
    fs::path location = m_Registry.NewProjectLocation;
    if (location.empty()) {
        const fs::path docs = Platform::DocumentsDir();
        location = docs.empty() ? fs::current_path() : docs / "FractalEngine Projects";
    }
    CopyTo(m_NewLocation, sizeof(m_NewLocation), Platform::ToUtf8(location));

    // "Meu Jogo", "Meu Jogo 2"... sem colidir com pastas que já existem no local
    std::string name = "Meu Jogo";
    std::error_code ec;
    for (int n = 2; fs::exists(location / Platform::FromUtf8(name), ec) && n < 100; ++n)
        name = "Meu Jogo " + std::to_string(n);
    CopyTo(m_NewName, sizeof(m_NewName), name);

    m_NewStarterScene = true;
    ValidateNewProject();
    m_OpenNewModal = true;
}

void ProjectManager::ValidateNewProject()
{
    const std::string name(m_NewName);
    const fs::path location = Platform::FromUtf8(m_NewLocation);

    m_NewTarget = Platform::ToUtf8((location / Platform::FromUtf8(name)).lexically_normal().make_preferred());
    m_NewError  = Project::ValidateName(name);
    if (!m_NewError.empty()) return;

    if (location.empty())        { m_NewError = "Escolha onde criar o projeto."; return; }
    if (!location.is_absolute()) { m_NewError = "Use um caminho completo, por exemplo C:\\Jogos."; return; }

    std::error_code ec;
    const fs::path target = location / Platform::FromUtf8(name);
    if (fs::exists(target, ec) && !fs::is_empty(target, ec))
        m_NewError = "Já existe uma pasta com esse nome nesse local.";
}

// ─────────────────────────────────────────────────────────────────────────────
//  Modais
// ─────────────────────────────────────────────────────────────────────────────

bool ProjectManager::DrawNewProjectModal(ProjectInfo& chosen)
{
    if (m_OpenNewModal) {
        ImGui::OpenPopup("Novo projeto###newProject");
        m_OpenNewModal = false;
    }

    ImGui::SetNextWindowSize({ 600.0f, 0.0f }, ImGuiCond_Always);
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, { 0.5f, 0.5f });
    if (!ImGui::BeginPopupModal("Novo projeto###newProject", nullptr, ImGuiWindowFlags_NoResize))
        return false;

    bool picked  = false;
    bool changed = false;

    ImGui::TextColored(Col::TextDim, "Nome do projeto");
    ImGui::SetNextItemWidth(-1.0f);
    if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
    changed |= ImGui::InputText("##name", m_NewName, sizeof(m_NewName));

    ImGui::Spacing();
    ImGui::TextColored(Col::TextDim, "Local");
    const bool native  = Platform::HasNativeDialogs();
    const char* browse = ICON_FA_FOLDER_OPEN "  Procurar...";
    const float browseW = native ? ImGui::CalcTextSize(browse).x + ImGui::GetStyle().FramePadding.x * 2.0f : 0.0f;
    ImGui::SetNextItemWidth(native ? -(browseW + ImGui::GetStyle().ItemSpacing.x) : -1.0f);
    changed |= ImGui::InputText("##location", m_NewLocation, sizeof(m_NewLocation));
    if (native) {
        ImGui::SameLine();
        if (ImGui::Button(browse)) {
            const fs::path dir = Platform::PickFolder("Onde criar o projeto", Platform::FromUtf8(m_NewLocation));
            if (!dir.empty()) {
                CopyTo(m_NewLocation, sizeof(m_NewLocation), Platform::ToUtf8(dir));
                changed = true;
            }
        }
    }

    ImGui::Spacing();
    ImGui::Checkbox("Criar cena inicial (câmera, luz, um cubo girando e o chão)", &m_NewStarterScene);
    ImGui::Spacing();

    if (changed) ValidateNewProject();

    if (m_NewError.empty()) {
        ImGui::PushStyleColor(ImGuiCol_Text, Col::TextDim);
        ImGui::TextWrapped(ICON_FA_FOLDER "  Pasta do projeto: %s", m_NewTarget.c_str());
    } else {
        ImGui::PushStyleColor(ImGuiCol_Text, Col::Error);
        ImGui::TextWrapped(ICON_FA_TRIANGLE_EXCLAMATION "  %s", m_NewError.c_str());
    }
    ImGui::PopStyleColor();

    ImGui::Spacing();
    ImGui::Separator();
    ImGui::Spacing();

    const bool valid = m_NewError.empty();
    ImGui::BeginDisabled(!valid);
    PushAccentButton();
    bool create = ImGui::Button(ICON_FA_PLUS "  Criar e abrir", { 160.0f, 0.0f });
    PopAccentButton();
    ImGui::EndDisabled();
    create |= valid && ImGui::IsKeyPressed(ImGuiKey_Enter, false);

    if (create) {
        std::string err;
        ProjectInfo info;
        if (Project::Create(Platform::FromUtf8(m_NewLocation), m_NewName, m_NewStarterScene, info, &err)) {
            m_Registry.NewProjectLocation = Platform::FromUtf8(m_NewLocation);
            chosen = std::move(info);
            picked = true;
            ImGui::CloseCurrentPopup();
        } else {
            m_NewError = err;
        }
    }

    ImGui::SameLine();
    if (ImGui::Button("Cancelar", { 110.0f, 0.0f }) || ImGui::IsKeyPressed(ImGuiKey_Escape, false))
        ImGui::CloseCurrentPopup();

    ImGui::EndPopup();
    return picked;
}

bool ProjectManager::DrawImportModal(ProjectInfo& chosen)
{
    if (m_OpenImportModal) {
        ImGui::OpenPopup("Importar pasta###importProject");
        m_OpenImportModal = false;
    }

    ImGui::SetNextWindowSize({ 560.0f, 0.0f }, ImGuiCond_Always);
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, { 0.5f, 0.5f });
    if (!ImGui::BeginPopupModal("Importar pasta###importProject", nullptr, ImGuiWindowFlags_NoResize))
        return false;

    bool picked = false;
    ImGui::TextWrapped("Esta pasta ainda não é um projeto do FractalEngine:");
    ImGui::PushStyleColor(ImGuiCol_Text, Col::Accent);
    ImGui::TextWrapped("%s", Platform::ToUtf8(m_ImportDir.lexically_normal().make_preferred()).c_str());
    ImGui::PopStyleColor();
    ImGui::Spacing();
    ImGui::PushStyleColor(ImGuiCol_Text, Col::TextDim);
    ImGui::TextWrapped("Importar cria o arquivo project.fractal e, se faltar, a pasta assets/. "
                       "Nenhum arquivo que já está na pasta é alterado ou apagado.");
    ImGui::PopStyleColor();

    ImGui::Spacing();
    ImGui::Separator();
    ImGui::Spacing();

    PushAccentButton();
    if (ImGui::Button(ICON_FA_FOLDER_PLUS "  Importar e abrir", { 170.0f, 0.0f })) {
        std::string err;
        ProjectInfo info;
        if (Project::Import(m_ImportDir, info, &err)) {
            chosen = std::move(info);
            picked = true;
        } else {
            ShowError(err);
        }
        ImGui::CloseCurrentPopup();
    }
    PopAccentButton();
    ImGui::SameLine();
    if (ImGui::Button("Cancelar", { 110.0f, 0.0f }) || ImGui::IsKeyPressed(ImGuiKey_Escape, false))
        ImGui::CloseCurrentPopup();

    ImGui::EndPopup();
    return picked;
}

bool ProjectManager::DrawPathModal(ProjectInfo& chosen)
{
    if (m_OpenPathModal) {
        ImGui::OpenPopup("Abrir projeto###openPath");
        m_OpenPathModal = false;
    }

    ImGui::SetNextWindowSize({ 560.0f, 0.0f }, ImGuiCond_Always);
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, { 0.5f, 0.5f });
    if (!ImGui::BeginPopupModal("Abrir projeto###openPath", nullptr, ImGuiWindowFlags_NoResize))
        return false;

    bool picked = false;
    ImGui::TextColored(Col::TextDim, "Caminho da pasta do projeto");
    ImGui::SetNextItemWidth(-1.0f);
    if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
    const bool enter = ImGui::InputText("##path", m_PathBuf, sizeof(m_PathBuf), ImGuiInputTextFlags_EnterReturnsTrue);
    ImGui::Spacing();

    PushAccentButton();
    if ((ImGui::Button("Abrir", { 110.0f, 0.0f }) || enter) && m_PathBuf[0]) {
        ImGui::CloseCurrentPopup();
        picked = TryOpen(Platform::FromUtf8(m_PathBuf), chosen);
    }
    PopAccentButton();
    ImGui::SameLine();
    if (ImGui::Button("Cancelar", { 110.0f, 0.0f }) || ImGui::IsKeyPressed(ImGuiKey_Escape, false))
        ImGui::CloseCurrentPopup();

    ImGui::EndPopup();
    return picked;
}

void ProjectManager::DrawErrorModal()
{
    if (m_OpenErrorModal) {
        ImGui::OpenPopup("Erro###pmError");
        m_OpenErrorModal = false;
    }

    ImGui::SetNextWindowSize({ 480.0f, 0.0f }, ImGuiCond_Always);
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, { 0.5f, 0.5f });
    if (!ImGui::BeginPopupModal("Erro###pmError", nullptr, ImGuiWindowFlags_NoResize))
        return;

    ImGui::PushStyleColor(ImGuiCol_Text, Col::Error);
    ImGui::TextUnformatted(ICON_FA_CIRCLE_XMARK);
    ImGui::PopStyleColor();
    ImGui::SameLine();
    ImGui::TextWrapped("%s", m_Error.c_str());
    ImGui::Spacing();
    if (ImGui::Button("OK", { 100.0f, 0.0f }) || ImGui::IsKeyPressed(ImGuiKey_Enter, false) ||
        ImGui::IsKeyPressed(ImGuiKey_Escape, false))
        ImGui::CloseCurrentPopup();
    ImGui::EndPopup();
}
