#pragma once

// Small helpers for the Windows side of the lock. The guard and the AI plugin use them.

#ifdef _WIN32

#include <filesystem>
#include <optional>
#include <string>
#include <vector>
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

namespace WinUtil
{
std::wstring Wide(const std::string& text);
std::string Utf8(const std::wstring& text);

/// A handle that closes itself
class Handle
{
public:
    Handle() = default;
    explicit Handle(HANDLE h)
        : m_h(h == INVALID_HANDLE_VALUE ? nullptr : h)
    {
    }
    Handle(Handle&& other) noexcept
        : m_h(other.Release())
    {
    }
    Handle& operator=(Handle&& other) noexcept
    {
        Reset(other.Release());
        return *this;
    }
    ~Handle() { Reset(); }
    HANDLE Get() const { return m_h; }
    explicit operator bool() const { return m_h != nullptr; }
    HANDLE Release()
    {
        HANDLE h = m_h;
        m_h = nullptr;
        return h;
    }
    void Reset(HANDLE h = nullptr)
    {
        if (m_h != nullptr) {
            CloseHandle(m_h);
        }
        m_h = h;
    }

private:
    HANDLE m_h = nullptr;
};

/// The real path of an existing file or folder, with all links, junctions and short names resolved
std::optional<std::filesystem::path> RealPath(const std::filesystem::path& path);

/// Open a file or folder itself, never the target of a link or junction. Returns an empty handle for a link
Handle OpenNoLink(const std::filesystem::path& path, DWORD access, DWORD share, DWORD disposition = OPEN_EXISTING);

/// A random name of letters and digits
std::string RandomName();

/// Run a program without a window and wait. Gets `input`, `output` receives what it prints. Returns its exit code
int Run(const std::wstring& commandLine, const std::string& input, std::string& output);
} // namespace WinUtil

#endif
