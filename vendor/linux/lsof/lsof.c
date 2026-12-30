/* lsof for programs under LINUX.BIN: TCP sockets only, from /proc/sdos/tcp
   (PID PARENT FD LOCAL REMOTE; REMOTE is - for a socket that listens).
     lsof [-P] [-n] [-l] [-t] [-F FIELDS] [-i [TCP][@HOST][:PORT]]
   Fields: p process, R its parent, u user, f descriptor, P protocol, n name. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

static char host[64], port[16]; static int udp, numbers;

static int wanted(const char* end) {
    const char* c = strrchr(end, ':'); if (!c) return 0;
    if (port[0] && strcmp(c + 1, port)) return 0;
    return !host[0] || (strlen(host) == (size_t)(c - end) && !strncmp(end, host, (size_t)(c - end)));
}
static void address(const char* a) {
    if (*a == '4' || *a == '6') a++;
    if (!strncasecmp(a, "TCP", 3)) a += 3; else if (!strncasecmp(a, "UDP", 3)) { a += 3; udp = 1; }
    if (*a == '@') { a++; size_t n = strcspn(a, ":"); if (n >= sizeof(host)) n = sizeof(host) - 1; memcpy(host, a, n); host[n] = 0; a += n; if (!strcmp(host, "localhost")) strcpy(host, "127.0.0.1"); }
    if (*a == ':') { strncpy(port, a + 1, sizeof(port) - 1); }
}
/* As the real one: names in place of addresses unless -n. */
static void name(char* end) { if (!strncmp(end, "127.0.0.1:", 10)) { char p[32]; strcpy(p, end + 9); strcpy(end, "localhost"); strcat(end, p); } }
int main(int argc, char** argv) {
    const char* fields = 0; int only_pid = 0, last = -1, found = 0;
    for (int i = 1; i < argc; i++) {
        const char* a = argv[i]; if (*a != '-') { fprintf(stderr, "lsof: files are not supported here: %s\n", a); return 1; }
        for (a++; *a; a++) {
            if (*a == 'n') { numbers = 1; continue; }
            if (*a == 'P' || *a == 'l' || *a == 'a' || *a == 'w') continue;
            if (*a == 't') { only_pid = 1; continue; }
            if (*a == 'F' || *a == 'i') { const char* v = a[1] ? a + 1 : i + 1 < argc && argv[i + 1][0] != '-' ? argv[++i] : ""; if (*a == 'F') fields = *v ? v : "pRufPn"; else address(v); break; }
            fprintf(stderr, "lsof: unknown option -%c\n", *a); return 1;
        }
    }
    FILE* f = fopen("/proc/sdos/tcp", "r"); if (!f) { fprintf(stderr, "lsof: no /proc/sdos/tcp\n"); return 1; }
    int pid, up, fd; char here[64], there[64];
    while (!udp && fscanf(f, "%d %d %d %63s %63s", &pid, &up, &fd, here, there) == 5) {
        int listens = !strcmp(there, "-"); if (!wanted(here) && (listens || !wanted(there))) continue;
        if (!numbers) { name(here); name(there); }
        if (only_pid) { if (pid != last) printf("%d\n", pid); }
        else if (fields) {
            if (pid != last) { printf("p%d\n", pid); if (strchr(fields, 'R')) printf("R%d\n", up); if (strchr(fields, 'u')) printf("u0\n"); }
            printf("f%d\n", fd); if (strchr(fields, 'P')) printf("PTCP\n");
            if (strchr(fields, 'n')) printf(listens ? "n%s\n" : "n%s->%s\n", here, there);
        } else { if (!found) printf("    PID    PPID   FD  NODE NAME\n"); printf(listens ? "%7d %7d %4d  TCP  %s (LISTEN)\n" : "%7d %7d %4d  TCP  %s->%s (ESTABLISHED)\n", pid, up, fd, here, there); }
        last = pid; found++;
    }
    fclose(f); return !found;
}
