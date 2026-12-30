// temporary: what does the MXC lock do to the clipboard on a real Windows?
#include <windows.h>
#include <stdio.h>
#include <string>

static std::wstring Read()
{
    std::wstring s;
    if (!OpenClipboard(nullptr)) {
        printf("  read: OpenClipboard failed %lu\n", GetLastError());
        return s;
    }
    HANDLE h = GetClipboardData(CF_UNICODETEXT);
    if (!h) {
        printf("  read: GetClipboardData failed %lu\n", GetLastError());
    } else if (const wchar_t* p = static_cast<const wchar_t*>(GlobalLock(h))) {
        s = p;
        GlobalUnlock(h);
    }
    CloseClipboard();
    return s;
}

static void Write(const wchar_t* text)
{
    if (!OpenClipboard(nullptr)) {
        printf("  write: OpenClipboard failed %lu\n", GetLastError());
        return;
    }
    BOOL emptied = EmptyClipboard();
    printf("  write: EmptyClipboard %d err %lu\n", emptied, GetLastError());
    size_t n = (wcslen(text) + 1) * sizeof(wchar_t);
    HGLOBAL g = GlobalAlloc(GMEM_MOVEABLE, n);
    memcpy(GlobalLock(g), text, n);
    GlobalUnlock(g);
    HANDLE r = SetClipboardData(CF_UNICODETEXT, g);
    printf("  write: SetClipboardData %p err %lu\n", r, GetLastError());
    CloseClipboard();
}

/// Try to write and to read the clipboard: Windows must refuse both. MXC does not do this with the limits of a job that
/// a program can ask for, so only trying shows it. The text that the user has copied is not changed: it is not emptied,
/// and a lock that does not work only gets one more format of its own. nullptr: the clipboard is protected
const char* CheckClipboard()
{
    const UINT format = RegisterClipboardFormatW(L"CodeLiteLockCheck");
    // Another program can have the clipboard open for a moment
    bool is_open = false;
    for (int i = 0; i < 40 && !is_open; ++i) {
        is_open = OpenClipboard(nullptr);
        if (!is_open) {
            Sleep(50);
        }
    }
    if (!is_open || format == 0) {
        return "The protection of the clipboard could not be checked.";
    }
    struct Close {
        ~Close() { CloseClipboard(); }
    } close;

    HGLOBAL data = GlobalAlloc(GMEM_MOVEABLE | GMEM_ZEROINIT, sizeof(wchar_t));
    if (data == nullptr) {
        return "The protection of the clipboard could not be checked.";
    }
    SetLastError(ERROR_SUCCESS);
    if (SetClipboardData(format, data) != nullptr) { // Windows owns the memory now
        return "The clipboard is not protected: it can be changed.";
    }
    const DWORD write_error = GetLastError();
    GlobalFree(data);
    SetLastError(ERROR_SUCCESS);
    const bool has_read = GetClipboardData(CF_UNICODETEXT) != nullptr;
    if (write_error != ERROR_ACCESS_DENIED || has_read || GetLastError() != ERROR_ACCESS_DENIED) {
        return "The clipboard is not protected.";
    }
    return nullptr;
}

int main(int argc, char** argv)
{
    std::string mode = argc > 1 ? argv[1] : "";
    if (mode == "set") {
        Write(L"OUTSIDE-SECRET");
        return 0;
    }
    if (mode == "get") {
        wprintf(L"  clipboard now: '%ls'\n", Read().c_str());
        return 0;
    }
    if (mode == "clear") {
        OpenClipboard(nullptr);
        EmptyClipboard();
        CloseClipboard();
        return 0;
    }
    if (mode == "add") {
        // write without emptying, a format of its own
        const UINT format = RegisterClipboardFormatW(L"CodeLiteLockCheck");
        BOOL o = OpenClipboard(nullptr);
        printf("  open %d, format %u\n", o, format);
        HGLOBAL g = GlobalAlloc(GMEM_MOVEABLE | GMEM_ZEROINIT, 2);
        SetLastError(0);
        HANDLE r = SetClipboardData(format, g);
        printf("  SetClipboardData without empty: %p err %lu\n", r, GetLastError());
        SetLastError(0);
        HANDLE d = GetClipboardData(CF_UNICODETEXT);
        printf("  GetClipboardData: %p err %lu\n", d, GetLastError());
        SetLastError(0);
        d = GetClipboardData(format);
        printf("  GetClipboardData own format: %p err %lu\n", d, GetLastError());
        CloseClipboard();
        return 0;
    }
    if (mode == "nothing") {
        printf("  inside did nothing\n");
        return 0;
    }
    if (mode == "check") {
        const char* why = CheckClipboard();
        printf("  CHECK: %s\n", why ? why : "protected");
        return 0;
    }
    JOBOBJECT_BASIC_UI_RESTRICTIONS ui{};
    BOOL q = QueryInformationJobObject(nullptr, JobObjectBasicUIRestrictions, &ui, sizeof(ui), nullptr);
    printf("  job query %d err %lu flags 0x%lx\n", q, q ? 0 : GetLastError(), ui.UIRestrictionsClass);
    BOOL in = FALSE;
    IsProcessInJob(GetCurrentProcess(), nullptr, &in);
    printf("  in job %d\n", in);
    printf("  sequence %lu formats %d text-available %d\n", GetClipboardSequenceNumber(), CountClipboardFormats(),
           IsClipboardFormatAvailable(CF_UNICODETEXT));
    printf("  station %p desktop %p owner %p\n", GetProcessWindowStation(), GetThreadDesktop(GetCurrentThreadId()),
           GetClipboardOwner());
    wprintf(L"  read gave: '%ls'\n", Read().c_str());
    Write(L"INSIDE-WROTE");
    wprintf(L"  read after write: '%ls'\n", Read().c_str());
    fflush(stdout);
    return 0;
}
