#include "ScriptEditorPanel.hpp"
#include "AssetLoader.hpp"
#include "EditorIcons.hpp"
#include "EditorTheme.hpp"
#include "Platform.hpp"

#include <TextEditor.h>
#include <imgui.h>

#include <algorithm>
#include <cctype>
#include <fstream>
#include <sstream>

namespace fs = std::filesystem;

// ─────────────────────────────────────────────────────────────────────────────
//  Document
// ─────────────────────────────────────────────────────────────────────────────

struct ScriptEditorPanel::Document
{
    fs::path           path;              ///< Absolute.
    std::string        name;              ///< File name, UTF-8.
    std::string        shortName;         ///< AssetLoader::displayName — matches Lua chunk names.
    TextEditor         editor;
    size_t             savedUndoIndex = 0;
    bool               crlf           = false;
    fs::file_time_type mtime{};
    bool               changedOnDisk  = false;
    int                pendingLine    = 0;   ///< 1-based; applied after the first Render.

    bool Dirty() const { return editor.GetUndoIndex() != savedUndoIndex; }
};

static bool ReadTextFile(const fs::path& path, std::string& text, bool& crlf)
{
    std::ifstream in(path, std::ios::binary);
    if (!in.is_open()) return false;
    std::ostringstream ss;
    ss << in.rdbuf();
    std::string raw = ss.str();

    if (raw.size() >= 3 && (unsigned char)raw[0] == 0xEF && (unsigned char)raw[1] == 0xBB && (unsigned char)raw[2] == 0xBF)
        raw.erase(0, 3);   // BOM

    crlf = raw.find("\r\n") != std::string::npos;
    text.clear();
    text.reserve(raw.size());
    for (char c : raw)
        if (c != '\r') text += c;
    return true;
}

static void ConfigureEditor(TextEditor& ed, const fs::path& path)
{
    std::string ext = Platform::ToUtf8(path.extension());
    std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) { return (char)std::tolower(c); });
    // Shaders da engine usam .vert/.frag; a definição GLSL só registra .glsl
    if (ext == ".vert" || ext == ".frag" || ext == ".geom" || ext == ".comp") ext = ".glsl";
    ed.SetLanguage(TextEditor::LookupLanguageByExtension(ext));

    ed.SetTabSize(4);
    ed.SetInsertSpacesOnTabs(true);
    ed.SetAutoIndentEnabled(true);
    ed.SetShowMatchingBrackets(true);
    ed.SetCompletePairedGlyphs(true);
    ed.SetShowLineNumbersEnabled(true);
    ed.SetShowCurrentLineHighlightEnabled(true);

    TextEditor::Palette pal = TextEditor::GetDarkPalette();
    pal[(size_t)TextEditor::Color::background] = ImGui::ColorConvertFloat4ToU32(EditorTheme::Color::BgDeep);
    ed.SetPalette(pal);
}

static bool SamePath(const fs::path& a, const fs::path& b)
{
    std::error_code ec;
    if (fs::equivalent(a, b, ec)) return true;
    return a.lexically_normal() == b.lexically_normal();
}

// ─────────────────────────────────────────────────────────────────────────────

ScriptEditorPanel::ScriptEditorPanel()  = default;
ScriptEditorPanel::~ScriptEditorPanel() = default;

bool ScriptEditorPanel::Open(const fs::path& path, int line)
{
    const fs::path abs = path.is_absolute() ? path : fs::absolute(AssetLoader::assetsRoot() / path);

    for (size_t i = 0; i < m_Docs.size(); ++i) {
        if (!SamePath(m_Docs[i]->path, abs)) continue;
        m_SelectRequest = (int)i;
        m_FocusRequest  = true;
        if (line > 0) m_Docs[i]->pendingLine = line;
        return true;
    }

    std::string text;
    bool crlf = false;
    if (!ReadTextFile(abs, text, crlf)) {
        Log(true, "Não foi possível abrir " + Platform::ToUtf8(abs));
        return false;
    }

    auto doc = std::make_unique<Document>();
    doc->path      = abs;
    doc->name      = Platform::ToUtf8(abs.filename());
    doc->shortName = AssetLoader::displayName(abs);
    doc->crlf      = crlf;
    std::error_code ec;
    doc->mtime     = fs::last_write_time(abs, ec);
    ConfigureEditor(doc->editor, abs);
    doc->editor.SetText(text);
    doc->savedUndoIndex = doc->editor.GetUndoIndex();
    doc->pendingLine    = line;

    m_Docs.push_back(std::move(doc));
    m_SelectRequest = (int)m_Docs.size() - 1;
    m_FocusRequest  = true;
    return true;
}

bool ScriptEditorPanel::HasUnsavedChanges() const
{
    return std::any_of(m_Docs.begin(), m_Docs.end(), [](const auto& d) { return d->Dirty(); });
}

bool ScriptEditorPanel::Save(Document& doc)
{
    std::string text = doc.editor.GetText();
    if (doc.crlf) {
        std::string out;
        out.reserve(text.size() + text.size() / 16);
        for (char c : text) { if (c == '\n') out += '\r'; out += c; }
        text.swap(out);
    }

    std::ofstream file(doc.path, std::ios::binary | std::ios::trunc);
    if (!file.is_open() || !(file << text)) {
        Log(true, "Falha ao salvar " + doc.shortName);
        return false;
    }
    file.close();

    std::error_code ec;
    doc.mtime          = fs::last_write_time(doc.path, ec);
    doc.savedUndoIndex = doc.editor.GetUndoIndex();
    doc.changedOnDisk  = false;
    doc.editor.ClearMarkers();
    Log(false, "Script salvo: " + doc.shortName);
    return true;
}

bool ScriptEditorPanel::SaveAll()
{
    bool ok = true;
    for (auto& d : m_Docs)
        if (d->Dirty()) ok = Save(*d) && ok;
    return ok;
}

bool ScriptEditorPanel::Reload(Document& doc)
{
    std::string text;
    bool crlf = false;
    if (!ReadTextFile(doc.path, text, crlf)) return false;

    const TextEditor::DocPos cursor = doc.editor.GetMainCursorPosition();
    const size_t firstRow = doc.editor.GetFirstVisibleRow();
    doc.editor.SetText(text);
    doc.editor.SetCursor(cursor);
    doc.editor.ScrollToLine(firstRow, TextEditor::Scroll::alignTop);

    std::error_code ec;
    doc.crlf           = crlf;
    doc.mtime          = fs::last_write_time(doc.path, ec);
    doc.savedUndoIndex = doc.editor.GetUndoIndex();
    doc.changedOnDisk  = false;
    return true;
}

void ScriptEditorPanel::Close(size_t index)
{
    if (index >= m_Docs.size()) return;
    m_Docs.erase(m_Docs.begin() + (ptrdiff_t)index);
    if (m_ActiveIndex >= (int)m_Docs.size()) m_ActiveIndex = (int)m_Docs.size() - 1;
}

// Arquivos editados fora (VS Code etc.): aba limpa recarrega sozinha,
// aba com edições pendentes mostra uma barra perguntando o que fazer.
void ScriptEditorPanel::PollExternalChanges()
{
    const double now = ImGui::GetTime();
    if (now - m_LastPoll < 1.0) return;
    m_LastPoll = now;

    for (auto& d : m_Docs) {
        std::error_code ec;
        const auto t = fs::last_write_time(d->path, ec);
        if (ec || t == d->mtime) continue;
        d->mtime = t;
        if (d->Dirty())
            d->changedOnDisk = true;
        else if (Reload(*d))
            Log(false, "Recarregado (alterado fora do editor): " + d->shortName);
    }
}

void ScriptEditorPanel::ReportLuaError(const std::string& message)
{
    for (auto& d : m_Docs) {
        // Lua encurta nomes longos para "...fim/do/caminho.lua", então casa pelo fim.
        size_t pos = message.find(d->shortName + ":");
        size_t nameLen = d->shortName.size();
        if (pos == std::string::npos) {
            pos = message.find("/" + d->name + ":");
            if (pos != std::string::npos) { pos += 1; nameLen = d->name.size(); }
        }
        if (pos == std::string::npos) continue;

        size_t p = pos + nameLen + 1;
        int line = 0;
        while (p < message.size() && std::isdigit((unsigned char)message[p]))
            line = line * 10 + (message[p++] - '0');
        if (line <= 0) continue;

        std::string text = message.substr(p);
        if (!text.empty() && text[0] == ':') text.erase(0, 1);
        while (!text.empty() && text[0] == ' ') text.erase(0, 1);

        d->editor.AddMarker((size_t)(line - 1),
                            IM_COL32(240, 90, 90, 255), IM_COL32(240, 90, 90, 48),
                            text, text);
    }
}

void ScriptEditorPanel::ClearErrorMarkers()
{
    for (auto& d : m_Docs) d->editor.ClearMarkers();
}

// ─────────────────────────────────────────────────────────────────────────────
//  UI
// ─────────────────────────────────────────────────────────────────────────────

void ScriptEditorPanel::DrawToolbar(Document* active)
{
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, { 8.0f, 5.0f });
    ImGui::PushStyleColor(ImGuiCol_ChildBg, EditorTheme::Color::BgBase);
    ImGui::BeginChild("##scriptToolbar", { 0.0f, ImGui::GetFrameHeight() + 10.0f },
                      ImGuiChildFlags_AlwaysUseWindowPadding,
                      ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);

    ImGui::BeginDisabled(!active || !active->Dirty());
    if (ImGui::Button(ICON_FA_FLOPPY_DISK " Salvar") && active) Save(*active);
    ImGui::EndDisabled();
    ImGui::SetItemTooltip("Ctrl+S");

    ImGui::SameLine();
    ImGui::BeginDisabled(!HasUnsavedChanges());
    if (ImGui::Button("Salvar todos")) SaveAll();
    ImGui::EndDisabled();
    ImGui::SetItemTooltip("Ctrl+Shift+S");

    ImGui::SameLine();
    ImGui::BeginDisabled(!active);
    if (ImGui::Button(ICON_FA_ARROW_ROTATE_LEFT " Recarregar") && active) Reload(*active);
    ImGui::SetItemTooltip("Descarta as alterações e lê o arquivo do disco");
    ImGui::SameLine();
    if (ImGui::Button(ICON_FA_ARROW_UP_RIGHT_FROM_SQUARE " Abrir no editor externo") && active && OnOpenExternal)
        OnOpenExternal(active->path, (int)active->editor.GetMainCursorPosition().line + 1);
    ImGui::EndDisabled();

    if (active) {
        const auto pos = active->editor.GetMainCursorPosition();
        char info[96];
        snprintf(info, sizeof(info), "Ln %zu, Col %zu   %s", pos.line + 1, pos.index + 1,
                 active->editor.GetLanguageName().c_str());
        const float w = ImGui::CalcTextSize(info).x;
        ImGui::SameLine(std::max(ImGui::GetCursorPosX() + 8.0f, ImGui::GetWindowWidth() - w - 10.0f));
        ImGui::AlignTextToFramePadding();
        ImGui::TextColored(EditorTheme::Color::TextDim, "%s", info);
    }

    ImGui::EndChild();
    ImGui::PopStyleColor();
    ImGui::PopStyleVar();
}

void ScriptEditorPanel::Draw(bool* open)
{
    m_Focused = false;
    PollExternalChanges();

    if (open && *open) {
        if (m_FocusRequest) { ImGui::SetNextWindowFocus(); m_FocusRequest = false; }
        ImGui::SetNextWindowSize({ 820.0f, 560.0f }, ImGuiCond_FirstUseEver);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, { 0.0f, 0.0f });
        const bool visible = ImGui::Begin(ICON_FA_CODE "  Script Editor###Script Editor", open,
                                          ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
        ImGui::PopStyleVar();

        if (visible) {
            m_Focused = ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows);

            Document* active = (m_ActiveIndex >= 0 && m_ActiveIndex < (int)m_Docs.size())
                ? m_Docs[m_ActiveIndex].get() : nullptr;
            DrawToolbar(active);

            if (m_Docs.empty()) {
                ImGui::SetCursorPos({ 16.0f, ImGui::GetCursorPosY() + 16.0f });
                ImGui::BeginGroup();
                ImGui::TextColored(EditorTheme::Color::TextDim, "Nenhum script aberto.");
                ImGui::TextColored(EditorTheme::Color::TextDim,
                    "Dê duplo clique num .lua no Asset Browser, ou use o botão Editar do componente Script.");
                ImGui::EndGroup();
            } else if (ImGui::BeginTabBar("##scriptTabs",
                           ImGuiTabBarFlags_Reorderable | ImGuiTabBarFlags_FittingPolicyScroll)) {
                int closeIndex = -1;
                for (size_t i = 0; i < m_Docs.size(); ++i) {
                    Document& d = *m_Docs[i];
                    ImGuiTabItemFlags flags = d.Dirty() ? ImGuiTabItemFlags_UnsavedDocument : 0;
                    if ((int)i == m_SelectRequest) flags |= ImGuiTabItemFlags_SetSelected;

                    bool keepOpen = true;
                    const std::string label = d.name + "###" + Platform::ToUtf8(d.path);
                    const bool selected = ImGui::BeginTabItem(label.c_str(), &keepOpen, flags);
                    ImGui::SetItemTooltip("%s", d.shortName.c_str());

                    if (selected) {
                        m_ActiveIndex = (int)i;

                        if (d.changedOnDisk) {
                            ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4{ 0.35f, 0.27f, 0.05f, 1.0f });
                            ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, { 8.0f, 4.0f });
                            ImGui::BeginChild("##diskChanged", { 0.0f, ImGui::GetFrameHeight() + 8.0f },
                                              ImGuiChildFlags_AlwaysUseWindowPadding);
                            ImGui::AlignTextToFramePadding();
                            ImGui::TextUnformatted(ICON_FA_TRIANGLE_EXCLAMATION "  O arquivo mudou no disco.");
                            ImGui::SameLine();
                            if (ImGui::SmallButton("Recarregar do disco")) Reload(d);
                            ImGui::SameLine();
                            if (ImGui::SmallButton("Manter minha versão")) d.changedOnDisk = false;
                            ImGui::EndChild();
                            ImGui::PopStyleVar();
                            ImGui::PopStyleColor();
                        }

                        ImGui::PushFont(EditorTheme::Fonts().Mono, 0.0f);
                        d.editor.Render("##code", ImGui::GetContentRegionAvail());
                        ImGui::PopFont();

                        if (d.pendingLine > 0) {
                            const size_t ln = (size_t)(d.pendingLine - 1);
                            d.editor.SetCursor(TextEditor::DocPos(ln, 0));
                            d.editor.ScrollToLine(ln, TextEditor::Scroll::alignMiddle);
                            d.editor.SetFocus();
                            d.pendingLine = 0;
                        }
                        ImGui::EndTabItem();
                    }
                    if (!keepOpen) closeIndex = (int)i;
                }
                m_SelectRequest = -1;
                ImGui::EndTabBar();

                if (closeIndex >= 0) {
                    if (m_Docs[closeIndex]->Dirty()) m_ConfirmClose = closeIndex;
                    else                             Close((size_t)closeIndex);
                }
            }

            // Atalhos do editor de código
            const ImGuiIO& io = ImGui::GetIO();
            if (m_Focused && io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_S, false)) {
                if (io.KeyShift)  SaveAll();
                else if (active)  Save(*active);
            }
        }
        ImGui::End();
    }

    DrawCloseConfirm();
}

void ScriptEditorPanel::DrawCloseConfirm()
{
    if (m_ConfirmClose >= 0) {
        ImGui::OpenPopup("Alterações não salvas###closeScript");
    }

    ImGui::SetNextWindowSize({ 380.0f, 0.0f }, ImGuiCond_Always);
    if (!ImGui::BeginPopupModal("Alterações não salvas###closeScript", nullptr, ImGuiWindowFlags_NoResize))
        return;

    if (m_ConfirmClose < 0 || m_ConfirmClose >= (int)m_Docs.size()) {
        m_ConfirmClose = -1;
        ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
        return;
    }

    Document& d = *m_Docs[m_ConfirmClose];
    ImGui::TextWrapped("%s tem alterações não salvas.", d.name.c_str());
    ImGui::Spacing();

    if (ImGui::Button("Salvar", { 100.0f, 0.0f })) {
        if (Save(d)) Close((size_t)m_ConfirmClose);
        m_ConfirmClose = -1;
        ImGui::CloseCurrentPopup();
    }
    ImGui::SameLine();
    if (ImGui::Button("Descartar", { 100.0f, 0.0f })) {
        Close((size_t)m_ConfirmClose);
        m_ConfirmClose = -1;
        ImGui::CloseCurrentPopup();
    }
    ImGui::SameLine();
    if (ImGui::Button("Cancelar", { 100.0f, 0.0f })) {
        m_ConfirmClose = -1;
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}
