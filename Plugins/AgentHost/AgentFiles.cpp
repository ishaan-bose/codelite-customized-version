#include "AgentFiles.hpp"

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
