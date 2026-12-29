#include "clWindowsTools.hpp"

#include <doctest.h>

#ifdef __WXMSW__
#include <string>
#include <wx/msw/wrapwin.h>
#endif

TEST_CASE("The folder of the Windows tools has a simple path")
{
    CHECK(clWindowsTools::GetToolsFolderFor("C:\\Users\\bo\\AppData\\Local") ==
          "C:\\Users\\bo\\AppData\\Local\\CodeLite\\tools");
    const wxString bo = clWindowsTools::GetToolsFolderFor("C:\\Users\\Bo Li\\AppData\\Local");
    CHECK(bo.StartsWith("C:\\CodeLiteTools-"));
    CHECK(bo != clWindowsTools::GetToolsFolderFor("C:\\Users\\Al Li\\AppData\\Local"));
    CHECK(clWindowsTools::GetToolsFolderFor(wxString::FromUTF8("C:\\Users\\Jos\xc3\xa9\\AppData\\Local"))
              .StartsWith("C:\\CodeLiteTools-"));
    CHECK(clWindowsTools::GetToolsFolderFor("").StartsWith("C:\\CodeLiteTools-"));
}

#ifdef __WXMSW__
// The terminal of CodeLite starts cmd.exe like this and types UTF-8 into it through a pipe
TEST_CASE("The terminal of Windows goes into a folder with a letter outside of ASCII")
{
    wchar_t temp[MAX_PATH];
    ::GetTempPathW(MAX_PATH, temp);
    const std::wstring folder = std::wstring(temp) + L"codelite-jos\u00e9";
    ::CreateDirectoryW(folder.c_str(), nullptr);

    SECURITY_ATTRIBUTES inherit{sizeof(SECURITY_ATTRIBUTES), nullptr, TRUE};
    HANDLE in_read = nullptr, in_write = nullptr, out_read = nullptr, out_write = nullptr;
    REQUIRE(::CreatePipe(&in_read, &in_write, &inherit, 0));
    REQUIRE(::CreatePipe(&out_read, &out_write, &inherit, 1 << 16));
    ::SetHandleInformation(in_write, HANDLE_FLAG_INHERIT, 0);
    ::SetHandleInformation(out_read, HANDLE_FLAG_INHERIT, 0);

    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    startup.dwFlags = STARTF_USESTDHANDLES;
    startup.hStdInput = in_read;
    startup.hStdOutput = out_write;
    startup.hStdError = out_write;
    PROCESS_INFORMATION process{};
    wchar_t command[] = L"cmd.exe /k chcp 65001>nul";
    REQUIRE(::CreateProcessW(
        nullptr, command, nullptr, nullptr, TRUE, CREATE_NO_WINDOW, nullptr, nullptr, &startup, &process));
    ::CloseHandle(in_read);
    ::CloseHandle(out_write);

    const std::string input =
        std::string(wxString(L"cd /d \"" + folder + L"\"").ToUTF8().data()) + "\r\ncd\r\nexit\r\n";
    DWORD count = 0;
    ::WriteFile(in_write, input.data(), static_cast<DWORD>(input.size()), &count, nullptr);
    CHECK(::WaitForSingleObject(process.hProcess, 30000) == WAIT_OBJECT_0);
    ::TerminateProcess(process.hProcess, 0);

    std::string output;
    char buffer[4096];
    while (::ReadFile(out_read, buffer, sizeof(buffer), &count, nullptr) && count > 0) {
        output.append(buffer, count);
    }
    INFO(output);
    // The prompt shows the folder, so look for the answer of "cd" in a line of its own
    CHECK(output.find("jos\xc3\xa9\r\n") != std::string::npos);
    CHECK(output.find("cannot find") == std::string::npos);

    ::CloseHandle(in_write);
    ::CloseHandle(out_read);
    ::CloseHandle(process.hProcess);
    ::CloseHandle(process.hThread);
    ::RemoveDirectoryW(folder.c_str());
}
#endif
