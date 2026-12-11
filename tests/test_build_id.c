/* test_build_id.c — 界面程序的版本资源里 Comments 是编出它的提交（构建时生成的 ashdesk_build.h），
 * 拿到一个 ashdesk.exe 不用运行它就能查出是哪个提交编的。参数：要查的程序路径 */
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ashdesk_build.h"

static int comments_of(const char *exe, char *out, size_t cap) {
    wchar_t path[MAX_PATH * 2];
    if (!MultiByteToWideChar(CP_UTF8, 0, exe, -1, path, (int)(sizeof path / sizeof path[0]))) return 0;
    DWORD ignored = 0;
    const DWORD size = GetFileVersionInfoSizeW(path, &ignored);
    void *block = size ? malloc(size) : NULL;
    wchar_t *text = NULL;
    UINT len = 0;
    int ok = block && GetFileVersionInfoW(path, 0, size, block) &&
             VerQueryValueW(block, L"\\StringFileInfo\\040904B0\\Comments", (void **)&text, &len) && len > 0 &&
             WideCharToMultiByte(CP_UTF8, 0, text, -1, out, (int)cap, NULL, NULL) > 0;
    free(block);
    return ok;
}

int main(int argc, char **argv) {
    int checks = 0, failures = 0;
    ++checks;
    if (argc < 2 || ASHDESK_BUILD_ID[0] == '\0') {
        fprintf(stderr, "FAIL: no program given, or ASHDESK_BUILD_ID is empty\n");
        ++failures;
    }
    for (int i = 1; i < argc; ++i) {
        char got[128] = "";
        ++checks;
        if (!comments_of(argv[i], got, sizeof got) || strcmp(got, ASHDESK_BUILD_ID) != 0) {
            fprintf(stderr, "FAIL %s: Comments \"%s\", want \"%s\"\n", argv[i], got, ASHDESK_BUILD_ID);
            ++failures;
        }
    }
    printf("test_build_id: checks=%d failures=%d\n", checks, failures);
    return failures ? 1 : 0;
}
