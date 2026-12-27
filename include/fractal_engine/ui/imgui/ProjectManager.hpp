/**
 * @file ProjectManager.hpp
 * @brief Start screen that lists recent projects and creates, opens or imports them.
 *
 * @ref Application shows it while no project is open, and again after
 * File > Project Manager closes the current project.
 */
#pragma once
#include "Project.hpp"

#include <filesystem>
#include <string>
#include <vector>

class ProjectManager
{
public:
    ProjectManager();

    /**
     * @brief Draws the screen over the whole window.
     * @return @c true on the frame the user picks a project; it is written to @p chosen.
     */
    bool Draw(ProjectInfo& chosen);

    /// Moves @p info to the top of the recent list and saves the list.
    void MarkOpened(const ProjectInfo& info);

    /// Shows @p message in a modal on the next frame (e.g. a project that failed to open).
    void ShowError(const std::string& message);

    /// Rereads the recent list and checks which project folders still exist.
    void Reload();

private:
    void DrawHeader();
    bool DrawToolbar(ProjectInfo& chosen);
    bool DrawList(ProjectInfo& chosen);
    bool DrawFooter(ProjectInfo& chosen);
    bool DrawNewProjectModal(ProjectInfo& chosen);
    bool DrawImportModal(ProjectInfo& chosen);
    bool DrawPathModal(ProjectInfo& chosen);
    void DrawErrorModal();

    void BeginNewProject();
    bool BrowseForProject(ProjectInfo& chosen);
    void ValidateNewProject();
    /// Opens @p dir if it is a project; otherwise asks whether to import it.
    bool TryOpen(const std::filesystem::path& dir, ProjectInfo& chosen);
    bool OpenEntry(size_t index, ProjectInfo& chosen);
    void RemoveEntry(size_t index);

    ProjectRegistry   m_Registry;
    std::vector<bool> m_Missing;        ///< Per entry: folder or project.fractal not found.
    int               m_Selected = -1;
    char              m_Filter[128] = {};

    // Novo projeto
    bool        m_OpenNewModal = false;
    char        m_NewName[128]     = {};
    char        m_NewLocation[512] = {};
    bool        m_NewStarterScene  = true;
    std::string m_NewError;              ///< Why "Create" is disabled; empty when valid.
    std::string m_NewTarget;             ///< Folder that will be created (UTF-8).

    // Importar pasta sem project.fractal
    bool                  m_OpenImportModal = false;
    std::filesystem::path m_ImportDir;

    // Caminho digitado (sem diálogo nativo)
    bool m_OpenPathModal = false;
    char m_PathBuf[512]  = {};

    bool        m_OpenErrorModal = false;
    std::string m_Error;
};
