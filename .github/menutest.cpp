// Temporary: how does Windows size the names of a menu bar?
#include <windows.h>
#include <commctrl.h>
#include <cstdio>
struct UahMenu { HMENU menu; HDC dc; DWORD flags; };
struct UahMenuItem { int position; DWORD item_metrics[8]; DWORD popup_widths[4]; DWORD update : 2; };
struct UahMeasureItem { MEASUREITEMSTRUCT mis; UahMenu menu; UahMenuItem item; };
static int extra = 0;
static int mode = 0;
static int calls = 0;
LRESULT CALLBACK Proc(HWND h, UINT m, WPARAM w, LPARAM l)
{
    if (m == 0x0094) {
        LRESULT r = DefWindowProcW(h, m, w, l);
        auto& u = *reinterpret_cast<UahMeasureItem*>(l);
        ++calls;
        if (extra) {
            printf("  measure pos %d before %u x %u metrics %lu %lu %lu %lu\n", u.item.position, u.mis.itemWidth,
                   u.mis.itemHeight, u.item.item_metrics[0], u.item.item_metrics[1], u.item.item_metrics[2],
                   u.item.item_metrics[3]);
            u.mis.itemWidth += extra;
            u.mis.itemHeight = 36;
        }
        return r;
    }
    if (m == WM_MEASUREITEM && mode == 1) {
        auto& mi = *reinterpret_cast<MEASUREITEMSTRUCT*>(l);
        ++calls;
        mi.itemWidth = 40 + extra;
        mi.itemHeight = 36;
        return TRUE;
    }
    return DefWindowProcW(h, m, w, l);
}
static void Show(HWND h, HMENU menu, const char* tag)
{
    DrawMenuBar(h);
    printf("%s (calls %d):", tag, calls);
    for (int i = 0; i < GetMenuItemCount(menu); ++i) {
        RECT r{};
        GetMenuItemRect(h, menu, i, &r);
        printf(" %ldx%ld", r.right - r.left, r.bottom - r.top);
    }
    printf("\n");
}
static void Pump() { MSG msg; for (int i = 0; i < 50; ++i) { while (PeekMessageW(&msg, 0, 0, 0, PM_REMOVE)) DispatchMessageW(&msg); Sleep(10); } }
int wmain()
{
    setvbuf(stdout, 0, _IONBF, 0);
    INITCOMMONCONTROLSEX icc{sizeof(icc), ICC_STANDARD_CLASSES};
    InitCommonControlsEx(&icc);
    WNDCLASSW c{};
    c.lpfnWndProc = Proc;
    c.lpszClassName = L"t";
    RegisterClassW(&c);
    HMENU menu = CreateMenu();
    const wchar_t* names[] = {L"&File", L"&Edit", L"&Selection", L"AI"};
    for (auto n : names) AppendMenuW(menu, MF_POPUP, (UINT_PTR)CreatePopupMenu(), n);
    HWND h = CreateWindowW(L"t", L"t", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 0, 0, 900, 400, 0, menu, 0, 0);
    Pump();
    Show(h, menu, "normal");
    extra = 30;
    SetMenu(h, nullptr); SetMenu(h, menu); Pump();
    Show(h, menu, "uah after SetMenu");
    for (int i = 0; i < 4; ++i) {
        MENUITEMINFOW info{sizeof(info)};
        info.fMask = MIIM_STRING;
        info.dwTypeData = (LPWSTR)names[i];
        SetMenuItemInfoW(menu, i, TRUE, &info);
    }
    Pump();
    Show(h, menu, "uah after SetMenuItemInfo");
    HMENU other = CreateMenu();
    for (auto n : names) AppendMenuW(other, MF_POPUP, (UINT_PTR)CreatePopupMenu(), n);
    SetMenu(h, other); Pump();
    Show(h, other, "uah new menu");
    SetMenu(h, menu); Pump();
    Show(h, menu, "uah old menu again");
    mode = 1;
    for (int i = 0; i < 4; ++i) {
        MENUITEMINFOW info{sizeof(info)};
        info.fMask = MIIM_FTYPE | MIIM_DATA;
        info.fType = MFT_OWNERDRAW;
        info.dwItemData = i + 1;
        SetMenuItemInfoW(menu, i, TRUE, &info);
    }
    Pump();
    Show(h, menu, "ownerdraw");
    wchar_t text[64] = {};
    GetMenuStringW(menu, 0, text, 64, MF_BYPOSITION);
    printf("ownerdraw string: %ls\n", text);
    extra = 60;
    for (int i = 0; i < 4; ++i) {
        MENUITEMINFOW info{sizeof(info)};
        info.fMask = MIIM_FTYPE;
        info.fType = MFT_OWNERDRAW;
        SetMenuItemInfoW(menu, i, TRUE, &info);
    }
    Pump();
    Show(h, menu, "ownerdraw changed by SetMenuItemInfo");
    SetMenu(h, nullptr); SetMenu(h, menu); Pump();
    Show(h, menu, "ownerdraw changed, after SetMenu");
}
