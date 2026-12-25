#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <stdio.h>
#include <stdlib.h>

static void append_env_line(FILE *f, const wchar_t *name) {
    wchar_t buf[4096];
    DWORD n = GetEnvironmentVariableW(name, buf, (DWORD)(sizeof(buf) / sizeof(buf[0])));
    if (n > 0 && n < (DWORD)(sizeof(buf) / sizeof(buf[0]))) {
        fprintf(f, "env %ls=%ls\n", name, buf);
    } else {
        fprintf(f, "env %ls=<unset>\n", name);
    }
}

int wmain(int argc, wchar_t **argv) {
    wchar_t logPath[4096];
    DWORD n = GetEnvironmentVariableW(L"ASHDESK_TEST_LOG", logPath, (DWORD)(sizeof(logPath) / sizeof(logPath[0])));
    FILE *out = stdout;
    FILE *logFile = NULL;
    if (n > 0 && n < (DWORD)(sizeof(logPath) / sizeof(logPath[0]))) {
        logFile = _wfopen(logPath, L"wb");
        if (logFile) out = logFile;
    }

    fprintf(out, "argc=%d\n", argc);
    for (int i = 0; i < argc; ++i) {
        fprintf(out, "arg[%d]=%ls\n", i, argv[i]);
    }
    append_env_line(out, L"ASHDESK_BUNDLE_EXE");
    append_env_line(out, L"ASHDESK_BUNDLE_CONFIG");
    append_env_line(out, L"ASHDESK_PORTABLE_DIR");

    if (logFile) fclose(logFile);
    return 0;
}
