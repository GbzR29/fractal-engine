/**
 * @file EditorTheme.hpp
 * @brief Dark editor colour palette, ImGui style overrides and editor fonts.
 *
 * All colours are defined as @c constexpr @c ImVec4 constants in the
 * @ref EditorTheme::Color namespace. After @c ImGui::CreateContext() call
 * @ref EditorTheme::LoadFonts() and then @ref EditorTheme::Apply().
 */
#pragma once
#include <imgui.h>
#include <filesystem>

/// @brief Centralised visual style for the fractal-engine editor.
namespace EditorTheme
{
    /// @brief Colour constants used throughout all editor panels.
    namespace Color
    {
        // Backgrounds — hierarquia clara de profundidade
        constexpr ImVec4 BgDeep       = { 0.06f, 0.06f, 0.07f, 1.00f };
        constexpr ImVec4 BgBase       = { 0.10f, 0.10f, 0.11f, 1.00f };
        constexpr ImVec4 BgPanel      = { 0.15f, 0.15f, 0.17f, 1.00f };
        constexpr ImVec4 BgHover      = { 0.21f, 0.21f, 0.24f, 1.00f };
        constexpr ImVec4 BgActive     = { 0.26f, 0.26f, 0.29f, 1.00f };
        constexpr ImVec4 BgInput      = { 0.08f, 0.08f, 0.09f, 1.00f };

        // Accent — azul vivo
        constexpr ImVec4 Accent       = { 0.22f, 0.50f, 0.95f, 1.00f };
        constexpr ImVec4 AccentHover  = { 0.32f, 0.60f, 1.00f, 1.00f };
        constexpr ImVec4 AccentActive = { 0.16f, 0.40f, 0.85f, 1.00f };
        constexpr ImVec4 AccentDim    = { 0.22f, 0.50f, 0.95f, 0.18f };

        // Texto
        constexpr ImVec4 TextBright   = { 0.95f, 0.95f, 0.97f, 1.00f };
        constexpr ImVec4 TextNormal   = { 0.84f, 0.84f, 0.87f, 1.00f };
        constexpr ImVec4 TextDim      = { 0.48f, 0.48f, 0.52f, 1.00f };
        constexpr ImVec4 TextDisabled = { 0.33f, 0.33f, 0.36f, 1.00f };

        // Bordas
        constexpr ImVec4 Border       = { 0.17f, 0.17f, 0.20f, 1.00f };
        constexpr ImVec4 BorderBright = { 0.27f, 0.27f, 0.30f, 1.00f };
        constexpr ImVec4 BorderAccent = { 0.22f, 0.50f, 0.95f, 0.55f };

        // Status
        constexpr ImVec4 Success      = { 0.25f, 0.82f, 0.48f, 1.00f };
        constexpr ImVec4 Warning      = { 0.97f, 0.76f, 0.23f, 1.00f };
        constexpr ImVec4 Error        = { 0.95f, 0.34f, 0.34f, 1.00f };
        constexpr ImVec4 Info         = { 0.30f, 0.72f, 0.96f, 1.00f };

        // Tipos de entidade / asset (hierarquia, browser)
        constexpr ImVec4 TypeCamera   = { 0.36f, 0.62f, 0.98f, 1.00f };
        constexpr ImVec4 TypeLight    = { 0.98f, 0.80f, 0.28f, 1.00f };
        constexpr ImVec4 TypeMesh     = { 0.34f, 0.80f, 0.55f, 1.00f };
        constexpr ImVec4 TypeScript   = { 0.75f, 0.52f, 0.95f, 1.00f };
        constexpr ImVec4 TypeAudio    = { 0.95f, 0.60f, 0.30f, 1.00f };
        constexpr ImVec4 TypeEmpty    = { 0.55f, 0.55f, 0.60f, 1.00f };

        // Transparente
        constexpr ImVec4 None         = { 0.00f, 0.00f, 0.00f, 0.00f };
    }

    /// Base font size in pixels, before DPI scaling.
    constexpr float kFontSize = 15.0f;

    /// Fonts loaded by @ref LoadFonts. Any of them may be @c nullptr (then the
    /// current font is used), so call sites can pass them straight to PushFont.
    struct FontSet
    {
        ImFont* Regular  = nullptr;  ///< Inter + Font Awesome icons. The default font.
        ImFont* Bold     = nullptr;  ///< Inter SemiBold + icons, for headers.
        ImFont* Mono     = nullptr;  ///< JetBrains Mono, for the code editor and console.
        bool    HasIcons = false;    ///< @c false when fa-solid-900.ttf was missing.
    };

    /**
     * @brief Loads the editor fonts from @p fontDir (Inter, Font Awesome, JetBrains Mono).
     *        Missing files fall back to ImGui's built-in font, so the editor still starts.
     */
    void LoadFonts(const std::filesystem::path& fontDir);

    /// @return The fonts loaded by @ref LoadFonts.
    const FontSet& Fonts();

    /// @brief Applies all colour overrides and style variables to the current ImGui context.
    ///        Call once after @c ImGui::CreateContext() and before the first frame.
    void Apply();
}
