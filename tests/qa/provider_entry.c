/* Native provider entry point for the QA test, forwarding argv without a shell. */
#include <stdio.h>
#include <stdlib.h>
#ifdef _WIN32
#include <process.h>
#include <wchar.h>
int wmain(int argc, wchar_t **argv)
{
    const wchar_t *python = _wgetenv(L"QA_PYTHON");
    const wchar_t *script = _wgetenv(L"QA_SCRIPT");
    wchar_t name[32];
    wchar_t quoted[32768];
    if (!python || !script || wcslen(script) + 3 > sizeof(quoted) / sizeof(*quoted))
        return 91;
    for (int i = 0; i < argc; i++) {
        swprintf(name, sizeof(name) / sizeof(*name), L"QA_ARG_%d", i);
        /* Prefix so an actual empty argument survives _wputenv_s. */
        size_t length = wcslen(argv[i]) + 2;
        wchar_t *value = calloc(length, sizeof(*value));
        if (!value)
            return 92;
        swprintf(value, length, L"x%ls", argv[i]);
        int result = _wputenv_s(name, value);
        free(value);
        if (result)
            return 92;
    }
    swprintf(name, sizeof(name) / sizeof(*name), L"%d", argc);
    if (_wputenv_s(L"QA_ARGC", name))
        return 92;
    swprintf(quoted, sizeof(quoted) / sizeof(*quoted), L"\"%ls\"", script);
    const wchar_t *args[] = {L"python", L"-B", quoted, NULL};
    return (int)_wspawnv(_P_WAIT, python, args);
}
#else
#include <string.h>
#include <unistd.h>
int main(int argc, char **argv)
{
    char *python = getenv("QA_PYTHON");
    char *script = getenv("QA_SCRIPT");
    if (!python || !script)
        return 91;
    char **args = calloc((size_t)argc + 3, sizeof(*args));
    if (!args)
        return 92;
    args[0] = python;
    args[1] = "-B";
    args[2] = script;
    memcpy(args + 3, argv + 1, (size_t)(argc - 1) * sizeof(*args));
    execv(python, args);
    return 93;
}
#endif
