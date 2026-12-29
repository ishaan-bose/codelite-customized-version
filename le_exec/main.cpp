// codelite-exec [--title "Text"] <command line>
// Runs a program in this console window, then keeps the window open until a key is pressed.
#include <conio.h>
#include <stdio.h>
#include <stdlib.h>
#include <wchar.h>
#include <windows.h>

namespace
{
/// The end of the first word of a command line, with the spaces after it
const wchar_t* skip_word(const wchar_t* text)
{
    bool quoted = false;
    for (; *text && (quoted || (*text != L' ' && *text != L'\t')); ++text) {
        if (*text == L'"') {
            quoted = !quoted;
        }
    }
    while (*text == L' ' || *text == L'\t') {
        ++text;
    }
    return text;
}

/// Ctrl+C stops the program. This window stays, to show what happened
BOOL WINAPI ignore_ctrl_c(DWORD type) { return type == CTRL_C_EVENT || type == CTRL_BREAK_EVENT; }
} // namespace

int main()
{
    // The command line is used as it is: "main" with arguments would lose the quotes and every letter that is not in
    // the code page of Windows
    const wchar_t* command = skip_word(GetCommandLineW());
    wchar_t title[260] = L"";
    if (wcsncmp(command, L"--title ", 8) == 0) {
        const wchar_t* start = command + 8;
        command = skip_word(start);
        const wchar_t quote = L'"';
        if (*start == quote) {
            ++start;
        }
        size_t length = 0;
        while (start[length] && start[length] != quote && length + 1 < 260) {
            ++length;
        }
        wmemcpy(title, start, length);
    }
    if (!*command) {
        printf("Usage: codelite-exec <program_name> [arguments...]\n");
        return 1;
    }
    SetConsoleTitleW(*title ? title : command);
    // Programs write UTF-8
    SetConsoleOutputCP(CP_UTF8);
    // CodeLite can start us with Ctrl+C switched off, and the program would get that too
    SetConsoleCtrlHandler(nullptr, FALSE);
    SetConsoleCtrlHandler(ignore_ctrl_c, TRUE);

    STARTUPINFOW si;
    PROCESS_INFORMATION pi;
    ZeroMemory(&si, sizeof(si));
    si.cb = sizeof(si);
    ZeroMemory(&pi, sizeof(pi));

    const ULONGLONG start_time = GetTickCount64();
    wchar_t* writable = _wcsdup(command); // CreateProcessW changes it
    DWORD ret = 1;
    if (CreateProcessW(nullptr, writable, nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi)) {
        WaitForSingleObject(pi.hProcess, INFINITE);
        GetExitCodeProcess(pi.hProcess, &ret);
        CloseHandle(pi.hProcess);
        CloseHandle(pi.hThread);
    } else {
        printf("Could not start the program. Windows error %lu\n", GetLastError());
    }
    free(writable);

    const unsigned long long elapsed = GetTickCount64() - start_time;
    // Windows uses these numbers when it stops a program that did something wrong
    const bool crashed = ret >= 0xC0000000 && ret != 0xC000013A /* Ctrl+C */;
    printf("\r\n==== Program exited with exit code: %lu%s ====\n", ret, crashed ? " (the program crashed)" : "");
    printf("Time elapsed: %02llu:%02llu.%03llu (MM:SS.MS)\n", elapsed / 60000, (elapsed / 1000) % 60, elapsed % 1000);
    printf("Press any key to continue...\n");
    fflush(stdout);
    _getch();
    return ret;
}
