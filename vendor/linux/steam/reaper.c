/* In place of Steam's "reaper", which is a 32-bit program. Steam starts a game with

       reaper SteamLaunch AppId=N -- steam-launch-wrapper -- CONTAINER ... -- GAME ARGUMENTS

   This one starts GAME by itself: the container needs namespaces and mounts, which LINUX.BIN has not,
   and the libraries it would bring lie in the root folder already. It ends when the game has.
   Games made with Unity get a small window, one thread for drawing and their log on the terminal,
   as the processor draws; /etc/game-args replaces these arguments when it is there.

   Built with the host's compiler: gcc -O2 -static-pie -o reaper reaper.c (Steam's folder has older libraries) */
#define _GNU_SOURCE
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/prctl.h>
#include <sys/wait.h>
#include <unistd.h>

int main(int n, char** v) {
    int at = 0; for (int i = 1; i < n; i++) if (!strcmp(v[i], "--")) at = i + 1;
    if (!at || at >= n) { fprintf(stderr, "reaper: nothing to start\n"); return 1; }
    char* a[64]; int k = 0; for (int i = at; i < n && k < 40; i++) a[k++] = v[i];
    char folder[4096]; snprintf(folder, sizeof(folder), "%s", v[at]); char* s = strrchr(folder, '/'); if (s) *s = 0;
    char unity[4200]; snprintf(unity, sizeof(unity), "%s/UnityPlayer.so", folder);
    static char text[1024]; FILE* f = fopen("/etc/game-args", "r"); size_t got = 0; if (f) { got = fread(text, 1, sizeof(text) - 1, f); fclose(f); }
    if (!f && !access(unity, R_OK)) strcpy(text, "-screen-fullscreen 0 -screen-width 960 -screen-height 540 -force-glcore -force-gfx-direct -logFile /dev/stdout"); (void)got;
    for (char* w = strtok(text, " \r\n\t"); w && k < 60; w = strtok(0, " \r\n\t")) a[k++] = w;
    a[k] = 0;
    const char* was = getenv("LD_LIBRARY_PATH"); static char path[8192]; snprintf(path, sizeof(path), "/usr/lib/sdos%s%s", was && *was ? ":" : "", was ? was : ""); setenv("LD_LIBRARY_PATH", path, 1);
    unsetenv("LD_PRELOAD");                     /* the overlay */
    setenv("SDOS_GL_LOG", "1", 0);
    fprintf(stderr, "reaper: starts"); for (int i = 0; i < k; i++) fprintf(stderr, " [%s]", a[i]); fprintf(stderr, "\nreaper: LD_LIBRARY_PATH=%s\n", path);
    prctl(PR_SET_CHILD_SUBREAPER, 1); pid_t p = fork(); if (p < 0) { perror("reaper: fork"); return 1; }
    if (!p) { execv(a[0], a); fprintf(stderr, "reaper: %s: %s\n", a[0], strerror(errno)); _exit(127); }
    int end = 0, rc; pid_t q; while ((q = wait(&rc)) > 0 || (q < 0 && errno == EINTR)) if (q == p) { end = rc; fprintf(stderr, "reaper: the game ended, status %x\n", rc); }
    return WIFEXITED(end) ? WEXITSTATUS(end) : 128 + WTERMSIG(end);
}
