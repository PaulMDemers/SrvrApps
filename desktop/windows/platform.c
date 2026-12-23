#include "host.h"
#include <windows.h>
#include <commdlg.h>
#include <shlobj.h>
#include <stdio.h>
#include <string.h>

int win_wide(const char *src, wchar_t *out, size_t capacity) {
    return capacity <= INT_MAX &&
           MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, src, -1, out, (int)capacity) > 0;
}
int win_utf8(const wchar_t *src, char *out, size_t capacity) {
    return capacity <= INT_MAX && WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, src, -1, out,
                                                      (int)capacity, NULL, NULL) > 0;
}

static HWND owner(win_app *a) {
    return SDL_GetPointerProperty(SDL_GetWindowProperties(a->host.window),
                                  SDL_PROP_WINDOW_WIN32_HWND_POINTER, NULL);
}

int win_choose(win_app *a, int save, const wchar_t *filter, const wchar_t *extension,
               char path[WIN_PATH]) {
    if (a->smoke)
        return 0;
    wchar_t file[WIN_PATH] = {0};
    OPENFILENAMEW d = {0};
    d.lStructSize = sizeof d;
    d.hwndOwner = owner(a);
    d.lpstrFile = file;
    d.nMaxFile = WIN_PATH;
    d.lpstrFilter = filter;
    d.lpstrDefExt = extension;
    d.Flags = OFN_NOCHANGEDIR | OFN_EXPLORER | OFN_PATHMUSTEXIST | OFN_HIDEREADONLY |
              (save ? OFN_OVERWRITEPROMPT : OFN_FILEMUSTEXIST);
    if (!(save ? GetSaveFileNameW(&d) : GetOpenFileNameW(&d))) {
        if (CommDlgExtendedError())
            win_status(a, "Could not open the file dialog");
        return 0;
    }
    if (win_utf8(file, path, WIN_PATH))
        return 1;
    win_status(a, "The path is too long");
    return 0;
}

int win_folder(win_app *a, char path[WIN_PATH]) {
    if (a->smoke)
        return 0;
    BROWSEINFOW info = {0};
    info.hwndOwner = owner(a);
    info.lpszTitle = L"Choose a folder";
    info.ulFlags = BIF_RETURNONLYFSDIRS | BIF_NEWDIALOGSTYLE;
    PIDLIST_ABSOLUTE item = SHBrowseForFolderW(&info);
    if (!item)
        return 0;
    wchar_t file[WIN_PATH];
    int ok =
        SHGetPathFromIDListEx(item, file, WIN_PATH, GPFIDL_DEFAULT) && win_utf8(file, path, WIN_PATH);
    CoTaskMemFree(item);
    if (!ok)
        win_status(a, "Choose a folder with a local or mounted path");
    return ok;
}

int win_write(const char *path, const void *data, size_t length) {
    wchar_t target[WIN_PATH], temp[WIN_PATH + 48];
    if (length > MAXDWORD || !win_wide(path, target, WIN_PATH))
        return 0;
    // Keep the temporary file beside its destination for a same-volume rename.
    swprintf(temp, SDL_arraysize(temp), L"%ls.%lu.%llu.tmp", target, GetCurrentProcessId(),
             GetTickCount64());
    HANDLE out = CreateFileW(temp, GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
    if (out == INVALID_HANDLE_VALUE)
        return 0;
    DWORD n;
    int ok = WriteFile(out, data, (DWORD)length, &n, NULL) && n == length && FlushFileBuffers(out);
    if (!CloseHandle(out))
        ok = 0;
    if (ok && MoveFileExW(temp, target, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
        return 1;
    DeleteFileW(temp);
    return 0;
}

int win_launch(win_app *a, const char *exe, const char *path) {
    const char *base = SDL_GetBasePath();
    if (a->smoke || !base || strpbrk(exe, "/\\:\"") || (path && strchr(path, '"')))
        return 0;
    char full[WIN_PATH];
    wchar_t file[WIN_PATH], arg[WIN_PATH], command[WIN_PATH * 2 + 8];
    if (snprintf(full, sizeof full, "%s%s", base, exe) >= WIN_PATH || !win_wide(full, file, WIN_PATH) ||
        !win_wide(path ? path : "", arg, WIN_PATH))
        return 0;
    // The optional argument is a file, or a directory ending in a separator.
    size_t n = wcslen(arg);
    if (n && arg[n - 1] == L'\\')
        arg[n - 1] = L'/';
    swprintf(command, SDL_arraysize(command), path ? L"\"%ls\" \"%ls\"" : L"\"%ls\"", file, arg);
    STARTUPINFOW start = {0};
    PROCESS_INFORMATION process;
    start.cb = sizeof start;
    if (!CreateProcessW(file, command, NULL, NULL, FALSE, 0, NULL, NULL, &start, &process))
        return 0;
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
    return 1;
}
