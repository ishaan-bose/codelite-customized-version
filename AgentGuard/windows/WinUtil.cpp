#ifdef _WIN32

#include "WinUtil.hpp"

#include <random>
#include <thread>

namespace WinUtil
{
std::wstring Wide(const std::string& text)
{
    const int n = MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0);
    std::wstring result(n, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), result.data(), n);
    return result;
}

std::string Utf8(const std::wstring& text)
{
    const int n =
        WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0, nullptr, nullptr);
    std::string result(n, '\0');
    WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), result.data(), n, nullptr, nullptr);
    return result;
}

std::optional<std::filesystem::path> RealPath(const std::filesystem::path& path)
{
    const Handle h(CreateFileW(path.c_str(),
                               0,
                               FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                               nullptr,
                               OPEN_EXISTING,
                               FILE_FLAG_BACKUP_SEMANTICS,
                               nullptr));
    if (!h) {
        return std::nullopt;
    }
    std::wstring buffer(32768, L'\0');
    const DWORD n = GetFinalPathNameByHandleW(h.Get(), buffer.data(), static_cast<DWORD>(buffer.size()), 0);
    if (n == 0 || n >= buffer.size()) {
        return std::nullopt;
    }
    buffer.resize(n);
    if (buffer.rfind(L"\\\\?\\UNC\\", 0) == 0) {
        buffer = L"\\\\" + buffer.substr(8);
    } else if (buffer.rfind(L"\\\\?\\", 0) == 0) {
        buffer = buffer.substr(4);
    }
    return std::filesystem::path(buffer);
}

Handle OpenNoLink(const std::filesystem::path& path, DWORD access, DWORD share, DWORD disposition)
{
    Handle h(CreateFileW(path.c_str(),
                         access,
                         share,
                         nullptr,
                         disposition,
                         FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT,
                         nullptr));
    BY_HANDLE_FILE_INFORMATION info{};
    if (!h || !GetFileInformationByHandle(h.Get(), &info) ||
        (info.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0) {
        return Handle();
    }
    return h;
}

std::string RandomName()
{
    std::random_device random;
    const char* letters = "abcdefghijklmnopqrstuvwxyz0123456789";
    std::string name;
    for (int i = 0; i < 24; ++i) {
        name += letters[random() % 36];
    }
    return name;
}

int Run(const std::wstring& commandLine, const std::string& input, std::string& output)
{
    SECURITY_ATTRIBUTES inherit{sizeof(inherit), nullptr, TRUE};
    HANDLE ends[4] = {};
    if (!CreatePipe(&ends[0], &ends[1], &inherit, 0) || !CreatePipe(&ends[2], &ends[3], &inherit, 0)) {
        return -1;
    }
    Handle inRead(ends[0]), inWrite(ends[1]), outRead(ends[2]), outWrite(ends[3]);
    SetHandleInformation(inWrite.Get(), HANDLE_FLAG_INHERIT, 0);
    SetHandleInformation(outRead.Get(), HANDLE_FLAG_INHERIT, 0);
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdInput = inRead.Get();
    si.hStdOutput = outWrite.Get();
    PROCESS_INFORMATION info{};
    std::wstring line = commandLine;
    if (!CreateProcessW(nullptr, line.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &info)) {
        return -1;
    }
    const Handle process(info.hProcess);
    const Handle thread(info.hThread);
    inRead.Reset();
    outWrite.Reset();
    std::thread writer([&input, &inWrite] {
        DWORD n = 0;
        for (size_t sent = 0; sent < input.size(); sent += n) {
            if (!WriteFile(inWrite.Get(), input.data() + sent, static_cast<DWORD>(input.size() - sent), &n, nullptr)) {
                break;
            }
        }
        inWrite.Reset();
    });
    char buffer[65536];
    DWORD n = 0;
    while (ReadFile(outRead.Get(), buffer, sizeof(buffer), &n, nullptr) && n > 0) {
        output.append(buffer, n);
    }
    writer.join();
    WaitForSingleObject(process.Get(), INFINITE);
    DWORD code = 1;
    GetExitCodeProcess(process.Get(), &code);
    return static_cast<int>(code);
}
} // namespace WinUtil

#endif
