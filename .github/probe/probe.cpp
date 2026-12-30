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
