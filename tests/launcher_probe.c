/* A synthetic child process for validating the generated launcher contract. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int main(int count, char **arguments) {
    FILE *file = fopen("launcher-probe.txt", "w");
    if (!file) return 1;
    for (int i = 1; i < count; ++i) fprintf(file, "argument=%s\n", arguments[i]);
    const char *names[] = {"PSP_DISC_ROOT", "SR_MEMSTICK", "SH_VIDEO_CONFIG", "SR_GPU_GE", "SR_NOINPUT"};
    for (unsigned i = 0; i < sizeof(names) / sizeof(names[0]); ++i)
        fprintf(file, "%s=%s\n", names[i], getenv(names[i]) ? getenv(names[i]) : "");
    fprintf(file, "pad_script=%s\n", getenv("SR_PADSCRIPT") ? getenv("SR_PADSCRIPT") : "");
    fclose(file);
    puts("Launcher stdout is captured");
    fputs("Launcher stderr is captured\n", stderr);
    return 0;
}
