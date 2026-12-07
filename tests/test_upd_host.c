#include <windows.h>
#include <stdlib.h>
#include <string.h>

int main(int argc, char **argv) {
    for (int i = 1; i < argc; ++i) {
        if (!strcmp(argv[i], "--sleep-ms") && i + 1 < argc) {
            Sleep((DWORD)strtoul(argv[i + 1], NULL, 10));
            return 0;
        }
        if (!strcmp(argv[i], "--list")) {
            wchar_t path[MAX_PATH];
            DWORD n = GetModuleFileNameW(NULL, path, MAX_PATH);
            if (n && n < MAX_PATH) {
                wchar_t *sl = wcsrchr(path, L'\\');
                if (sl && (size_t)(sl - path) + 20u < MAX_PATH) {
                    wcscpy(sl + 1, L"fail_health.flag");
                    if (GetFileAttributesW(path) != INVALID_FILE_ATTRIBUTES) return 1;
                }
            }
            return 0;
        }
    }
    return 0;
}
