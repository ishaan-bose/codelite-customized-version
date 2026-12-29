#include "AgentFiles.hpp"

#ifdef __WXMSW__

#include "../../AgentGuard/windows/WinUtil.hpp"

#include <algorithm>
#include <vector>
#include <wx/tokenzr.h>

using WinUtil::Handle;

namespace
{
/// Open the folder that holds `relative`, one step at a time and without links or junctions. While `open` lives, no
/// folder of the way can be renamed or replaced. `name` becomes the full path of the last part
bool OpenParent(
    const wxString& root, const wxString& relative, bool create, std::vector<Handle>& open, std::wstring& name)
{
    wxArrayString parts = wxStringTokenize(relative, "/\\", wxTOKEN_STRTOK);
    if (parts.empty()) {
        return false;
    }
    std::wstring path = root.ToStdWstring();
    for (size_t i = 0; i < parts.size(); ++i) {
        if (parts[i] == ".." || parts[i].Contains(":")) { // ":" would open a hidden stream
            return false;
        }
        Handle folder = WinUtil::OpenNoLink(path, FILE_LIST_DIRECTORY, FILE_SHARE_READ | FILE_SHARE_WRITE);
        if (!folder) {
            return false;
        }
        open.push_back(std::move(folder));
        path += L"\\" + parts[i].ToStdWstring();
        if (create && i + 1 < parts.size()) {
            CreateDirectoryW(path.c_str(), nullptr);
        }
    }
    name = path;
    return true;
}
} // namespace

bool AgentFiles::WriteInside(const wxString& root, const wxString& relative, const std::string& content)
{
    std::vector<Handle> open;
    std::wstring name;
    if (!OpenParent(root, relative, true, open, name)) {
        return false;
    }
    // A new file that then takes the place of the old one: the move replaces a link and does not follow it
    const std::wstring temp = name + L".codelite-new";
    DeleteFileW(temp.c_str());
    {
        const Handle file = WinUtil::OpenNoLink(temp, GENERIC_WRITE, 0, CREATE_NEW);
        DWORD n = 0;
        if (!file || !::WriteFile(file.Get(), content.data(), static_cast<DWORD>(content.size()), &n, nullptr) ||
            n != content.size()) {
            return false;
        }
    }
    return MoveFileExW(temp.c_str(), name.c_str(), MOVEFILE_REPLACE_EXISTING) != 0;
}

std::optional<std::string> AgentFiles::ReadInside(const wxString& root, const wxString& relative, size_t max_size)
{
    std::vector<Handle> open;
    std::wstring name;
    if (!OpenParent(root, relative, false, open, name)) {
        return std::nullopt;
    }
    const Handle file = WinUtil::OpenNoLink(name, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE);
    LARGE_INTEGER size{};
    if (!file || GetFileType(file.Get()) != FILE_TYPE_DISK || !GetFileSizeEx(file.Get(), &size) ||
        static_cast<ULONGLONG>(size.QuadPart) > max_size) {
        return std::nullopt;
    }
    std::string content;
    char buffer[16 * 1024];
    DWORD n = 0;
    while (ReadFile(file.Get(), buffer, sizeof(buffer), &n, nullptr) && n > 0 && content.size() <= max_size) {
        content.append(buffer, n);
    }
    return content;
}

bool AgentFiles::MakePrivateFolder(const wxString& path)
{
    // Folders in the folder of the user are private to the user by their rights
    const std::wstring name = path.ToStdWstring();
    if (!CreateDirectoryW(name.c_str(), nullptr) && GetLastError() != ERROR_ALREADY_EXISTS) {
        return false;
    }
    const Handle folder =
        WinUtil::OpenNoLink(name, FILE_LIST_DIRECTORY, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE);
    BY_HANDLE_FILE_INFORMATION info{};
    return folder && GetFileInformationByHandle(folder.Get(), &info) &&
           (info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
}

#else
#include <cerrno>
#include <cstdio>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#include <utility>
#include <vector>
#include <wx/tokenzr.h>

namespace
{
class Descriptor
{
public:
    explicit Descriptor(int fd = -1)
        : m_fd(fd)
    {
    }
    Descriptor(Descriptor&& other) noexcept
        : m_fd(std::exchange(other.m_fd, -1))
    {
    }
    Descriptor& operator=(Descriptor&& other) noexcept
    {
        std::swap(m_fd, other.m_fd);
        return *this;
    }
    ~Descriptor()
    {
        if (m_fd >= 0) {
            close(m_fd);
        }
    }
    int Get() const { return m_fd; }
    bool IsOk() const { return m_fd >= 0; }

private:
    int m_fd;
};

std::string ToPath(const wxString& text) { return text.ToStdString(wxConvUTF8); }

/// Open the folder that holds `relative`, one step at a time and without links. `name` becomes the last part
Descriptor OpenParent(const wxString& root, const wxString& relative, bool create, std::string& name)
{
    std::vector<std::string> parts;
    for (const wxString& part : wxStringTokenize(relative, "/", wxTOKEN_STRTOK)) {
        if (part == ".") {
            continue;
        }
        if (part == "..") {
            return Descriptor();
        }
        parts.push_back(ToPath(part));
    }
    if (parts.empty()) {
        return Descriptor();
    }
    name = parts.back();
    parts.pop_back();

    Descriptor folder(open(ToPath(root).c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC));
    for (const std::string& part : parts) {
        if (!folder.IsOk()) {
            break;
        }
        if (create) {
            mkdirat(folder.Get(), part.c_str(), 0755);
        }
        folder = Descriptor(openat(folder.Get(), part.c_str(), O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC));
    }
    return folder;
}
} // namespace

bool AgentFiles::WriteInside(const wxString& root, const wxString& relative, const std::string& content)
{
    std::string name;
    const Descriptor folder = OpenParent(root, relative, true, name);
    if (!folder.IsOk()) {
        return false;
    }
    // A new file that then takes the place of the old one: rename() replaces a link and does not follow it
    const std::string temp = "." + name + ".codelite-new";
    unlinkat(folder.Get(), temp.c_str(), 0);
    {
        const Descriptor file(
            openat(folder.Get(), temp.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600));
        if (!file.IsOk()) {
            return false;
        }
        for (size_t done = 0; done < content.size();) {
            const ssize_t n = write(file.Get(), content.data() + done, content.size() - done);
            if (n <= 0) {
                return false;
            }
            done += n;
        }
    }
    return renameat(folder.Get(), temp.c_str(), folder.Get(), name.c_str()) == 0;
}

std::optional<std::string> AgentFiles::ReadInside(const wxString& root, const wxString& relative, size_t max_size)
{
    std::string name;
    const Descriptor folder = OpenParent(root, relative, false, name);
    if (!folder.IsOk()) {
        return std::nullopt;
    }
    const Descriptor file(openat(folder.Get(), name.c_str(), O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC));
    struct stat info {
    };
    if (!file.IsOk() || fstat(file.Get(), &info) != 0 || !S_ISREG(info.st_mode) ||
        static_cast<size_t>(info.st_size) > max_size) {
        return std::nullopt;
    }
    std::string content;
    char buffer[16 * 1024];
    ssize_t n = 0;
    while ((n = read(file.Get(), buffer, sizeof(buffer))) > 0 && content.size() <= max_size) {
        content.append(buffer, n);
    }
    return content;
}

bool AgentFiles::MakePrivateFolder(const wxString& path)
{
    const std::string name = ToPath(path);
    if (mkdir(name.c_str(), 0700) != 0 && errno != EEXIST) {
        return false;
    }
    struct stat info {
    };
    return lstat(name.c_str(), &info) == 0 && S_ISDIR(info.st_mode) && info.st_uid == getuid() &&
           chmod(name.c_str(), 0700) == 0;
}

#endif
