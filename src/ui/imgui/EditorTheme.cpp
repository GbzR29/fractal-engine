#include "EditorTheme.hpp"
#include "EditorIcons.hpp"
#include "Platform.hpp"

#include <iostream>

namespace fs = std::filesystem;

namespace EditorTheme
{

static FontSet s_Fonts;

const FontSet& Fonts() { return s_Fonts; }

// Merges the Font Awesome glyphs into the font that was added just before.
static bool MergeIcons(ImFontAtlas* atlas, const fs::path& iconFile)
{
    static const ImWchar kIconRanges[] = { ICON_MIN_FA, ICON_MAX_16_FA, 0 };

    ImFontConfig cfg;
    cfg.MergeMode        = true;
    cfg.PixelSnapH       = true;
    cfg.GlyphMinAdvanceX = kFontSize;          // ícones com largura fixa alinham em colunas
    cfg.GlyphOffset      = { 0.0f, 0.5f };
    return atlas->AddFontFromFileTTF(Platform::ToUtf8(iconFile).c_str(),
                                     kFontSize * 0.9f, &cfg, kIconRanges) != nullptr;
}

void LoadFonts(const fs::path& fontDir)
{
    ImFontAtlas* atlas = ImGui::GetIO().Fonts;
    std::error_code ec;

    const fs::path regular = fontDir / "Inter-Regular.ttf";
    const fs::path bold    = fontDir / "Inter-SemiBold.ttf";
    const fs::path mono    = fontDir / "JetBrainsMono-Regular.ttf";
    const fs::path icons   = fontDir / "fa-solid-900.ttf";
    const bool     haveIcons = fs::exists(icons, ec);

    auto addText = [&](const fs::path& file) -> ImFont* {
        if (!fs::exists(file, ec)) return nullptr;
        ImFont* f = atlas->AddFontFromFileTTF(Platform::ToUtf8(file).c_str(), kFontSize);
        if (f && haveIcons) s_Fonts.HasIcons = MergeIcons(atlas, icons) || s_Fonts.HasIcons;
        return f;
    };

    // A primeira fonte adicionada vira a padrão do ImGui.
    s_Fonts.Regular = addText(regular);
    if (!s_Fonts.Regular) {
        std::cerr << "[Theme] " << Platform::ToUtf8(regular) << " não encontrado — usando a fonte padrão do ImGui.\n";
        s_Fonts.Regular = atlas->AddFontDefault();
    }
    s_Fonts.Bold = addText(bold);
    if (!s_Fonts.Bold) s_Fonts.Bold = s_Fonts.Regular;

    // A mono também recebe os ícones: o console desenha ícone + texto na mesma linha
    s_Fonts.Mono = addText(mono);
    if (!s_Fonts.Mono) s_Fonts.Mono = s_Fonts.Regular;

    if (!s_Fonts.HasIcons)
        std::cerr << "[Theme] Ícones indisponíveis (" << Platform::ToUtf8(icons) << ").\n";

    ImGui::GetStyle().FontSizeBase = kFontSize;
}

void Apply()
{
    ImGuiStyle& s = ImGui::GetStyle();

    // Arredondamento — moderno
    s.WindowRounding    = 6.0f;
    s.ChildRounding     = 4.0f;
    s.FrameRounding     = 4.0f;
    s.PopupRounding     = 6.0f;
    s.ScrollbarRounding = 6.0f;
    s.GrabRounding      = 4.0f;
    s.TabRounding       = 4.0f;

    // Bordas
    s.WindowBorderSize  = 1.0f;
    s.ChildBorderSize   = 0.0f;
    s.FrameBorderSize   = 0.0f;
    s.PopupBorderSize   = 1.0f;
    s.TabBorderSize     = 0.0f;
    s.TabBarBorderSize  = 1.0f;
    s.TabBarOverlineSize = 2.0f;

    // Espaçamento — um pouco mais de ar que o padrão do ImGui
    s.WindowPadding     = { 10.0f,  8.0f };
    s.FramePadding      = {  8.0f,  5.0f };
    s.ItemSpacing       = {  8.0f,  6.0f };
    s.ItemInnerSpacing  = {  6.0f,  4.0f };
    s.CellPadding       = {  6.0f,  4.0f };
    s.IndentSpacing     = 18.0f;
    s.ScrollbarSize     = 11.0f;
    s.GrabMinSize       = 12.0f;
    s.SeparatorTextBorderSize = 1.0f;
    s.WindowTitleAlign  = { 0.0f, 0.5f };
    s.WindowMenuButtonPosition = ImGuiDir_None;   // tira o triângulo das abas dockadas
#ifdef IMGUI_HAS_DOCK
    s.DockingSeparatorSize = 2.0f;
#endif

    // ── Cores ────────────────────────────────────────────────────────────────
    ImVec4* c = s.Colors;

    c[ImGuiCol_Text]                 = Color::TextNormal;
    c[ImGuiCol_TextDisabled]         = Color::TextDisabled;

    c[ImGuiCol_WindowBg]             = Color::BgBase;
    c[ImGuiCol_ChildBg]              = Color::None;
    c[ImGuiCol_PopupBg]              = { 0.12f, 0.12f, 0.14f, 0.98f };

    c[ImGuiCol_Border]               = Color::Border;
    c[ImGuiCol_BorderShadow]         = Color::None;

    c[ImGuiCol_FrameBg]              = Color::BgInput;
    c[ImGuiCol_FrameBgHovered]       = Color::BgHover;
    c[ImGuiCol_FrameBgActive]        = Color::BgActive;

    c[ImGuiCol_TitleBg]              = Color::BgDeep;
    c[ImGuiCol_TitleBgActive]        = { 0.09f, 0.09f, 0.11f, 1.0f };
    c[ImGuiCol_TitleBgCollapsed]     = Color::BgDeep;

    c[ImGuiCol_MenuBarBg]            = Color::BgDeep;

    c[ImGuiCol_ScrollbarBg]          = Color::None;
    c[ImGuiCol_ScrollbarGrab]        = Color::BgActive;
    c[ImGuiCol_ScrollbarGrabHovered] = Color::BorderBright;
    c[ImGuiCol_ScrollbarGrabActive]  = Color::Accent;

    c[ImGuiCol_CheckMark]            = Color::Accent;
    c[ImGuiCol_SliderGrab]           = Color::Accent;
    c[ImGuiCol_SliderGrabActive]     = Color::AccentActive;

    c[ImGuiCol_Button]               = Color::BgPanel;
    c[ImGuiCol_ButtonHovered]        = Color::BgHover;
    c[ImGuiCol_ButtonActive]         = Color::AccentActive;

    c[ImGuiCol_Header]               = Color::AccentDim;
    c[ImGuiCol_HeaderHovered]        = Color::BgHover;
    c[ImGuiCol_HeaderActive]         = Color::Accent;

    c[ImGuiCol_Separator]            = Color::Border;
    c[ImGuiCol_SeparatorHovered]     = Color::Accent;
    c[ImGuiCol_SeparatorActive]      = Color::AccentHover;

    c[ImGuiCol_ResizeGrip]           = Color::None;
    c[ImGuiCol_ResizeGripHovered]    = Color::Accent;
    c[ImGuiCol_ResizeGripActive]     = Color::AccentHover;

    // Abas: a selecionada se funde com o painel e ganha a linha de destaque em cima
    c[ImGuiCol_Tab]                       = Color::BgDeep;
    c[ImGuiCol_TabHovered]                = Color::BgHover;
    c[ImGuiCol_TabSelected]               = Color::BgBase;
    c[ImGuiCol_TabSelectedOverline]       = Color::Accent;
    c[ImGuiCol_TabDimmed]                 = Color::BgDeep;
    c[ImGuiCol_TabDimmedSelected]         = Color::BgBase;
    c[ImGuiCol_TabDimmedSelectedOverline] = Color::None;

#ifdef IMGUI_HAS_DOCK
    c[ImGuiCol_DockingPreview]       = Color::AccentDim;
    c[ImGuiCol_DockingEmptyBg]       = Color::BgDeep;
#endif

    c[ImGuiCol_PlotLines]            = Color::Accent;
    c[ImGuiCol_PlotLinesHovered]     = Color::AccentHover;
    c[ImGuiCol_PlotHistogram]        = Color::Accent;
    c[ImGuiCol_PlotHistogramHovered] = Color::AccentHover;

    c[ImGuiCol_TableHeaderBg]        = Color::BgPanel;
    c[ImGuiCol_TableBorderStrong]    = Color::Border;
    c[ImGuiCol_TableBorderLight]     = Color::BgHover;
    c[ImGuiCol_TableRowBg]           = Color::None;
    c[ImGuiCol_TableRowBgAlt]        = { 1.0f, 1.0f, 1.0f, 0.02f };

    c[ImGuiCol_TextSelectedBg]       = { 0.22f, 0.50f, 0.95f, 0.35f };
    c[ImGuiCol_DragDropTarget]       = Color::Accent;
    c[ImGuiCol_NavCursor]            = Color::Accent;
    c[ImGuiCol_NavWindowingHighlight]= Color::Accent;
    c[ImGuiCol_NavWindowingDimBg]    = { 0.0f, 0.0f, 0.0f, 0.40f };
    c[ImGuiCol_ModalWindowDimBg]     = { 0.0f, 0.0f, 0.0f, 0.55f };
}

} // namespace EditorTheme
