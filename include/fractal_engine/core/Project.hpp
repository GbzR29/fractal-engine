/**
 * @file Project.hpp
 * @brief Game projects on disk and the list of recent projects.
 *
 * A project is a folder with a @c project.fractal file and an @c assets/ folder:
 * @code
 *   MyGame/
 *     project.fractal      name, last opened scene
 *     assets/
 *       scenes/ scripts/ models/ textures/ audio/
 * @endcode
 * Asset paths in scenes are relative to @c assets/, so a project folder can be
 * moved or copied as a whole. Shaders and editor fonts belong to the engine and
 * are not copied into projects.
 */
#pragma once
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

struct ProjectInfo
{
    std::string           Name;
    std::filesystem::path Root;        ///< Folder holding project.fractal.
    std::string           LastScene;   ///< Scene reopened with the project, relative to assets/ (UTF-8).

    std::filesystem::path File()      const;
    std::filesystem::path AssetsDir() const { return Root / "assets"; }
};

namespace Project
{
    inline constexpr const char* kFileName = "project.fractal";

    /// @return @c true if @p dir contains a project.fractal.
    bool IsProjectDir(const std::filesystem::path& dir);

    /// Error message for a new project name, or an empty string if the name is usable.
    std::string ValidateName(const std::string& name);

    /**
     * @brief Creates @p parentDir / @p name with the project file, the asset folders and,
     *        with @p starterScene, a scene with a camera, a light, a cube and a floor.
     * Fails if the folder already exists and is not empty.
     */
    bool Create(const std::filesystem::path& parentDir, const std::string& name,
                bool starterScene, ProjectInfo& out, std::string* error = nullptr);

    /// Reads @p dirOrFile (the project folder or its project.fractal) and adds any missing asset folders.
    bool Load(const std::filesystem::path& dirOrFile, ProjectInfo& out, std::string* error = nullptr);

    /// Turns an existing folder into a project: writes project.fractal and the asset folders.
    bool Import(const std::filesystem::path& dir, ProjectInfo& out, std::string* error = nullptr);

    bool Save(const ProjectInfo& info, std::string* error = nullptr);

    // ── Projeto aberto no editor ────────────────────────────────────────────
    void               SetCurrent(const ProjectInfo& info);
    void               ClearCurrent();
    const ProjectInfo* Current();   ///< @c nullptr while the Project Manager is shown.

    /// Stores @p scenePath (absolute) as the scene to reopen with the current project.
    void RememberScene(const std::filesystem::path& scenePath);
}

/// Recent projects, kept in projects.json inside @ref Platform::UserDataDir().
class ProjectRegistry
{
public:
    struct Entry
    {
        std::string           Name;
        std::filesystem::path Path;
        int64_t               LastOpened = 0;   ///< Unix time, seconds.
    };

    void Load();
    bool Save() const;

    /// Adds @p info or moves it to the top, stamped with the current time.
    void Touch(const ProjectInfo& info);
    void Remove(const std::filesystem::path& path);

    const std::vector<Entry>& Entries() const { return m_Entries; }

    /// Parent folder of the last project created, offered again in "New project".
    std::filesystem::path NewProjectLocation;

private:
    std::vector<Entry> m_Entries;   ///< Most recent first.
};
