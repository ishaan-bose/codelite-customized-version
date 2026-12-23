#include "SearchDataBuilder.hpp"

#include "clStrings.h"
#include "clWorkspaceManager.h"
#include "frame.h"
#include "imanager.h"
#include "macros.h"
#include "project.h"
#include "workspace.h"

#include <wx/filename.h>
#include <wx/tokenzr.h>

namespace
{
void AddProjectFiles(const wxString& projectName, wxArrayString& files)
{
    if (!clCxxWorkspaceST::Get()->IsOpen()) {
        return;
    }
    ProjectPtr p = clCxxWorkspaceST::Get()->GetProject(projectName);
    if (p) {
        const Project::FilesMap_t& filesMap = p->GetFiles();
        if (!filesMap.empty()) {
            wxArrayString tmpArr;
            tmpArr.Alloc(filesMap.size());
            for (const auto& p : filesMap) {
                tmpArr.Add(p.second->GetFilename());
            }
            files.insert(files.end(), tmpArr.begin(), tmpArr.end());
        }
    }
}
} // namespace

wxArrayString SearchDataBuilder::GetNamedPlaces()
{
    return {wxGetTranslation(SEARCH_IN_WORKSPACE_FOLDER),
            wxGetTranslation(SEARCH_IN_WORKSPACE),
            wxGetTranslation(SEARCH_IN_PROJECT),
            wxGetTranslation(SEARCH_IN_CURR_FILE_PROJECT),
            wxGetTranslation(SEARCH_IN_CURRENT_FILE),
            wxGetTranslation(SEARCH_IN_OPEN_FILES)};
}

wxArrayString SearchDataBuilder::GetMissingFolders(const wxString& where)
{
    static const wxArrayString named_places = {SEARCH_IN_WORKSPACE_FOLDER,
                                               SEARCH_IN_WORKSPACE,
                                               SEARCH_IN_PROJECT,
                                               SEARCH_IN_CURR_FILE_PROJECT,
                                               SEARCH_IN_CURRENT_FILE,
                                               SEARCH_IN_OPEN_FILES};
    const wxArrayString translated_places = GetNamedPlaces();
    wxArrayString missing;
    for (const wxString& place : ::wxStringTokenize(where, ";\n", wxTOKEN_STRTOK)) {
        // "-": a pattern to exclude. The others: a file, a workspace, a project or a virtual folder
        const bool is_special = place.StartsWith("-") || place.StartsWith("F: ") || place.StartsWith("W: ") ||
                                place.StartsWith("V: ") || place.StartsWith("P: ");
        if (!is_special && named_places.Index(place) == wxNOT_FOUND && translated_places.Index(place) == wxNOT_FOUND &&
            !wxFileName::DirExists(place)) {
            missing.Add(place);
        }
    }
    return missing;
}

SearchData SearchDataBuilder::Build(const FindInFilesSession& options, const wxString& where)
{
    SearchData data;
    data.SetFindString(options.find_what);
    data.SetReplaceWith(options.replace_with);

    size_t flags = options.flags;
    // If the 'Skip comments' is ON, remove the
    // 'colour comments' flag
    if (flags & wxFRD_SKIP_COMMENTS) {
        flags &= ~wxFRD_COLOUR_COMMENTS;
    }
    data.SetMatchCase((flags & wxFRD_MATCHCASE) != 0);
    data.SetMatchWholeWord((flags & wxFRD_MATCHWHOLEWORD) != 0);
    data.SetRegularExpression((flags & wxFRD_REGULAREXPRESSION) != 0);
    data.SetDisplayScope((flags & wxFRD_DISPLAYSCOPE) != 0);
    data.SetEncoding(options.encoding);
    data.SetSkipComments(flags & wxFRD_SKIP_COMMENTS);
    data.SetSkipStrings(flags & wxFRD_SKIP_STRINGS);
    data.SetColourComments(flags & wxFRD_COLOUR_COMMENTS);
    data.SetEnablePipeSupport(flags & wxFRD_ENABLE_PIPE_SUPPORT);
    data.SetFileScannerFlags(options.files_scanner_flags);

    wxArrayString searchWhere = ::wxStringTokenize(where, ";\n", wxTOKEN_STRTOK);
    wxArrayString files;
    wxArrayString rootDirs;
    wxArrayString excludePattern;

    for (size_t i = 0; i < searchWhere.GetCount(); ++i) {
        const wxString& rootDir = searchWhere.Item(i);
        if (rootDir.StartsWith("-")) {
            // An exclude pattern
            excludePattern.Add(rootDir.Mid(1));
        } else if (rootDir.StartsWith("F: ")) {
            // a file
            files.Add(rootDir.Mid(3));
        } else if (rootDir.StartsWith("W: ")) {
            // Add all project files
            wxArrayString projects;
            clCxxWorkspaceST::Get()->GetProjectList(projects);
            for (size_t n = 0; n < projects.size(); ++n) {
                AddProjectFiles(projects.Item(n), files);
            }
        } else if (rootDir.StartsWith("V: ")) {
            // a virtual folder
            if (clCxxWorkspaceST::Get()->IsOpen()) {
                wxString vd = rootDir.Mid(3);
                vd.Replace("/", ":"); // Virtual directory is expecting colons as the separator
                wxString projectName = vd.BeforeFirst(':');
                vd = vd.AfterFirst(':');
                ProjectPtr p = clCxxWorkspaceST::Get()->GetProject(projectName);
                if (p) {
                    const wxArrayString vdFiles = p->GetFilesByVirtualDir(vd, true);
                    files.insert(files.end(), vdFiles.begin(), vdFiles.end());
                }
            }
        } else if (rootDir.StartsWith("P: ")) {
            // Project
            wxString projectName = rootDir.Mid(3);
            AddProjectFiles(projectName, files);

        } else if ((rootDir == wxGetTranslation(SEARCH_IN_WORKSPACE_FOLDER)) ||
                   (rootDir == SEARCH_IN_WORKSPACE_FOLDER)) {
            if (!clWorkspaceManager::Get().IsWorkspaceOpened()) {
                continue;
            }
            // Add the workspace folder
            rootDirs.Add(clWorkspaceManager::Get().GetWorkspace()->GetDir());

        } else if ((rootDir == wxGetTranslation(SEARCH_IN_WORKSPACE)) || (rootDir == SEARCH_IN_WORKSPACE)) {
            if (!clWorkspaceManager::Get().IsWorkspaceOpened()) {
                continue;
            }
            clWorkspaceManager::Get().GetWorkspace()->GetWorkspaceFiles(files);

        } else if ((rootDir == wxGetTranslation(SEARCH_IN_PROJECT)) || (rootDir == SEARCH_IN_PROJECT)) {
            if (!clWorkspaceManager::Get().IsWorkspaceOpened())
                continue;
            if (clWorkspaceManager::Get().GetWorkspace()->IsProjectSupported()) {
                // get the active project files
                clWorkspaceManager::Get().GetWorkspace()->GetProjectFiles("", files);
            } else {
                // search the entire workspace
                clWorkspaceManager::Get().GetWorkspace()->GetWorkspaceFiles(files);
            }

        } else if ((rootDir == wxGetTranslation(SEARCH_IN_CURR_FILE_PROJECT)) ||
                   (rootDir == SEARCH_IN_CURR_FILE_PROJECT)) {

            if (!clWorkspaceManager::Get().IsWorkspaceOpened())
                continue;
            IEditor* editor = clGetManager()->GetActiveEditor();
            if (!editor)
                continue;

            if (clWorkspaceManager::Get().GetWorkspace()->IsProjectSupported()) {
                wxString projectName =
                    clWorkspaceManager::Get().GetWorkspace()->GetProjectFromFile(editor->GetFileName());
                clWorkspaceManager::Get().GetWorkspace()->GetProjectFiles(projectName, files);
            } else {
                // search the entire workspace
                clWorkspaceManager::Get().GetWorkspace()->GetWorkspaceFiles(files);
            }

        } else if ((rootDir == wxGetTranslation(SEARCH_IN_CURRENT_FILE)) || (rootDir == SEARCH_IN_CURRENT_FILE)) {
            clEditor* editor = clMainFrame::Get()->GetMainBook()->GetActiveEditor();
            if (editor) {
                files.Add(editor->GetFileName().GetFullPath());
            }
        } else if ((rootDir == wxGetTranslation(SEARCH_IN_OPEN_FILES)) || (rootDir == SEARCH_IN_OPEN_FILES)) {
            std::vector<clEditor*> editors = clMainFrame::Get()->GetMainBook()->GetAllEditors();

            for (size_t n = 0; n < editors.size(); ++n) {
                clEditor* editor = dynamic_cast<clEditor*>(*(editors.begin() + n));
                if (editor) {
                    files.Add(editor->GetFileName().GetFullPath());
                }
            }
        } else if (wxFileName::DirExists(searchWhere.Item(i))) {
            rootDirs.Add(searchWhere.Item(i));
        }
    }

    // Remove duplicates
    wxStringSet_t filesSet;
    wxArrayString uniqueFiles;
    // Unique files may contain up to files.size() elements
    uniqueFiles.Alloc(files.size());
    for (const wxString& file : files) {
        if (filesSet.count(file) == 0) {
            filesSet.insert(file);
            uniqueFiles.Add(file);
        }
    }

    // Release unused memory
    uniqueFiles.Shrink();
    files.swap(uniqueFiles);

    data.SetFiles(files);       // list of files
    data.SetRootDirs(rootDirs); // folders
    data.UseNewTab(false);
    data.SetExcludePatterns(excludePattern);
    data.SetExtensions(options.files);
    return data;
}
