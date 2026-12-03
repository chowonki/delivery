// 단일 파일 실행기
// 안에 넣어 둔 프로그램(DeliveryCheckApp.exe)과 VC++ 런타임 DLL을
// %LOCALAPPDATA%\DeliveryCheck\<버전> 에 풀고 실행해요. 이미 풀려 있으면 바로 실행해요.
//
// payload.bin 형식 (리틀 엔디언):
//   u32 개수, 그다음 개수만큼 [u32 이름 글자 수][UTF-16 이름][u32 크기][내용]

#include <windows.h>
#include <strsafe.h>
#include "version.h"

#define TITLE L"탁송체크"
#define APP_EXE L"DeliveryCheckApp.exe"
#define PATH_MAX_CHARS 1024

static int fail(const wchar_t *message)
{
    MessageBoxW(NULL, message, TITLE, MB_OK | MB_ICONERROR);
    return 1;
}

static BOOL ensure_directory(const wchar_t *path)
{
    if (CreateDirectoryW(path, NULL)) return TRUE;
    DWORD a = GetFileAttributesW(path);
    return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY);
}

static BOOL read_u32(const BYTE **p, const BYTE *end, DWORD *value)
{
    if ((size_t)(end - *p) < 4) return FALSE;
    *value = (DWORD)(*p)[0] | ((DWORD)(*p)[1] << 8) | ((DWORD)(*p)[2] << 16) | ((DWORD)(*p)[3] << 24);
    *p += 4;
    return TRUE;
}

static BOOL safe_name(const wchar_t *name)
{
    if (!name[0] || name[0] == L'.') return FALSE;
    for (const wchar_t *c = name; *c; ++c)
        if (*c == L'\\' || *c == L'/' || *c == L':') return FALSE;
    return TRUE;
}

// 같은 크기의 파일이 이미 있으면 건너뛰어요 (버전마다 폴더가 달라요).
static BOOL write_file(const wchar_t *dir, const wchar_t *name, const BYTE *data, DWORD size)
{
    wchar_t path[PATH_MAX_CHARS], temp[PATH_MAX_CHARS];
    if (FAILED(StringCchPrintfW(path, PATH_MAX_CHARS, L"%ls\\%ls", dir, name))) return FALSE;

    WIN32_FILE_ATTRIBUTE_DATA info;
    if (GetFileAttributesExW(path, GetFileExInfoStandard, &info) &&
        info.nFileSizeHigh == 0 && info.nFileSizeLow == size)
        return TRUE;

    if (FAILED(StringCchPrintfW(temp, PATH_MAX_CHARS, L"%ls.%lu.tmp", path, GetCurrentProcessId()))) return FALSE;
    HANDLE file = CreateFileW(temp, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (file == INVALID_HANDLE_VALUE) return FALSE;
    DWORD written = 0;
    BOOL ok = WriteFile(file, data, size, &written, NULL) && written == size;
    CloseHandle(file);
    if (!ok) { DeleteFileW(temp); return FALSE; }
    if (!MoveFileExW(temp, path, MOVEFILE_REPLACE_EXISTING)) {
        DeleteFileW(temp);
        // 다른 창이 동시에 풀었으면 그 파일을 써요.
        return GetFileAttributesExW(path, GetFileExInfoStandard, &info) && info.nFileSizeLow == size;
    }
    return TRUE;
}

static BOOL extract(const wchar_t *dir)
{
    HRSRC res = FindResourceW(NULL, MAKEINTRESOURCEW(1), RT_RCDATA);
    if (!res) return FALSE;
    DWORD total = SizeofResource(NULL, res);
    HGLOBAL handle = LoadResource(NULL, res);
    const BYTE *p = handle ? (const BYTE *)LockResource(handle) : NULL;
    if (!p) return FALSE;
    const BYTE *end = p + total;

    DWORD count;
    if (!read_u32(&p, end, &count) || count == 0 || count > 64) return FALSE;
    for (DWORD i = 0; i < count; ++i) {
        DWORD chars, size;
        wchar_t name[MAX_PATH];
        if (!read_u32(&p, end, &chars) || chars == 0 || chars >= MAX_PATH) return FALSE;
        if ((size_t)(end - p) < (size_t)chars * 2) return FALSE;
        for (DWORD k = 0; k < chars; ++k) name[k] = (wchar_t)(p[k * 2] | (p[k * 2 + 1] << 8));
        name[chars] = L'\0';
        p += (size_t)chars * 2;
        if (!read_u32(&p, end, &size) || (size_t)(end - p) < size) return FALSE;
        if (!safe_name(name) || !write_file(dir, name, p, size)) return FALSE;
        p += size;
    }
    return TRUE;
}

// 예전 버전 폴더는 지울 수 있으면 지워요 (실행 중이면 그대로 둬요).
static void remove_old_versions(const wchar_t *base, const wchar_t *current)
{
    wchar_t pattern[PATH_MAX_CHARS];
    if (FAILED(StringCchPrintfW(pattern, PATH_MAX_CHARS, L"%ls\\*", base))) return;
    WIN32_FIND_DATAW dir;
    HANDLE find = FindFirstFileW(pattern, &dir);
    if (find == INVALID_HANDLE_VALUE) return;
    do {
        if (!(dir.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || dir.cFileName[0] == L'.' ||
            lstrcmpiW(dir.cFileName, current) == 0)
            continue;
        wchar_t sub[PATH_MAX_CHARS], files[PATH_MAX_CHARS], file[PATH_MAX_CHARS];
        if (FAILED(StringCchPrintfW(sub, PATH_MAX_CHARS, L"%ls\\%ls", base, dir.cFileName)) ||
            FAILED(StringCchPrintfW(files, PATH_MAX_CHARS, L"%ls\\*", sub)))
            continue;
        WIN32_FIND_DATAW f;
        HANDLE inner = FindFirstFileW(files, &f);
        if (inner != INVALID_HANDLE_VALUE) {
            do {
                if (f.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
                if (SUCCEEDED(StringCchPrintfW(file, PATH_MAX_CHARS, L"%ls\\%ls", sub, f.cFileName)))
                    DeleteFileW(file);
            } while (FindNextFileW(inner, &f));
            FindClose(inner);
        }
        RemoveDirectoryW(sub);
    } while (FindNextFileW(find, &dir));
    FindClose(find);
}

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE previous, PWSTR arguments, int show)
{
    (void)instance; (void)previous; (void)arguments; (void)show;
    wchar_t local[PATH_MAX_CHARS], base[PATH_MAX_CHARS], dir[PATH_MAX_CHARS], app[PATH_MAX_CHARS];

    DWORD n = GetEnvironmentVariableW(L"LOCALAPPDATA", local, PATH_MAX_CHARS);
    if (n == 0 || n >= PATH_MAX_CHARS) {
        n = GetTempPathW(PATH_MAX_CHARS, local);
        if (n == 0 || n >= PATH_MAX_CHARS) return fail(L"프로그램을 풀 폴더를 찾지 못했어요.");
        if (local[n - 1] == L'\\') local[n - 1] = L'\0';
    }
    if (FAILED(StringCchPrintfW(base, PATH_MAX_CHARS, L"%ls\\DeliveryCheck", local)) ||
        FAILED(StringCchPrintfW(dir, PATH_MAX_CHARS, L"%ls\\%ls", base, APP_VERSION)) ||
        FAILED(StringCchPrintfW(app, PATH_MAX_CHARS, L"%ls\\%ls", dir, APP_EXE)))
        return fail(L"경로가 너무 길어요.");

    if (!ensure_directory(base) || !ensure_directory(dir))
        return fail(L"프로그램을 풀 폴더를 만들지 못했어요.");
    if (!extract(dir))
        return fail(L"프로그램을 풀지 못했어요. 백신 프로그램이 막았는지 확인한 뒤 다시 실행해 주세요.");

    remove_old_versions(base, APP_VERSION);

    STARTUPINFOW startup = { sizeof(startup) };
    PROCESS_INFORMATION process;
    if (!CreateProcessW(app, NULL, NULL, NULL, FALSE, 0, NULL, dir, &startup, &process))
        return fail(L"프로그램을 시작하지 못했어요. .NET Framework 4.8이 설치돼 있는지 확인해 주세요.");
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
    return 0;
}
