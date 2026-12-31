// A Linux program for the test of LINUX.BIN: built with the normal gcc of Debian, dynamic and static.
// "linux_test shutdown ADDRESS PORT" needs a server that reads to the end, waits, and answers with the number of bytes.
#define _GNU_SOURCE
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <math.h>
#include <poll.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/epoll.h>
#include <sys/eventfd.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/timerfd.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
static int bad; static __thread int mine = 5; static pthread_mutex_t m = PTHREAD_MUTEX_INITIALIZER; static pthread_cond_t cv = PTHREAD_COND_INITIALIZER; static long sum; static int turn;
static void ck(const char* n, int ok) { printf("%s %s\n", ok ? "ok  " : "FAIL", n); if (!ok) { printf("     errno %d\n", errno); bad++; } fflush(stdout); }
static void* work(void* p) { long k = (long)p; mine = (int)k; double x = 0; for (int i = 1; i < 20000; i++) { x += sqrt(i) * k; if (i % 200 == 0) { pthread_mutex_lock(&m); sum += k; pthread_mutex_unlock(&m); } } return (void*)(long)(mine == k && x > 0); }
static void* pong(void* p) { for (int i = 0; i < 100; i++) { pthread_mutex_lock(&m); while (turn != 1) pthread_cond_wait(&cv, &m); turn = 0; pthread_cond_broadcast(&cv); pthread_mutex_unlock(&m); } return p; }
static volatile int got; static void on(int s) { got = s; }
static int half_close(const char* host, const char* port) {
    static char data[300000]; struct sockaddr_in to = {.sin_family = AF_INET, .sin_port = htons((unsigned short)atoi(port))}; inet_pton(AF_INET, host, &to.sin_addr);
    signal(SIGPIPE, SIG_IGN); int s = socket(AF_INET, SOCK_STREAM, 0); ck("connect", !connect(s, (void*)&to, sizeof to)); if (bad) return bad;
    size_t at = 0; while (at < sizeof data) { ssize_t n = write(s, data + at, sizeof data - at); if (n <= 0) break; at += (size_t)n; } ck("send", at == sizeof data);
    ck("shutdown", !shutdown(s, SHUT_WR)); ck("no more sending", write(s, "x", 1) == -1 && errno == EPIPE);
    char got[64] = ""; at = 0; for (ssize_t n; at < 63 && (n = read(s, got + at, 63 - at)) > 0;) at += (size_t)n; ck("the answer still arrives", atoi(got) == (int)sizeof data);
    close(s); printf("%d failed\n", bad); return bad;
}
int main(int argc, char** argv) {
    if (argc == 4 && !strcmp(argv[1], "shutdown")) return half_close(argv[2], argv[3]);
    if (argc > 1 && !strcmp(argv[1], "child")) { printf("child says %s\n", argv[2]); return 7; }
    pthread_t t[4]; int ok = 1; for (long i = 0; i < 4; i++) pthread_create(&t[i], 0, work, (void*)(i + 1)); for (int i = 0; i < 4; i++) { void* r; pthread_join(t[i], &r); ok &= r != 0; }
    ck("threads, thread-local data, floating point", ok && sum == 990 && mine == 5);
    pthread_create(&t[0], 0, pong, 0); for (int i = 0; i < 100; i++) { pthread_mutex_lock(&m); turn = 1; pthread_cond_broadcast(&cv); while (turn != 0) pthread_cond_wait(&cv, &m); pthread_mutex_unlock(&m); } pthread_join(t[0], 0); ck("condition variables", 1);
    struct timespec a, b; pthread_mutex_lock(&m); clock_gettime(CLOCK_REALTIME, &b); b.tv_nsec += 50000000; if (b.tv_nsec >= 1000000000) { b.tv_nsec -= 1000000000; b.tv_sec++; } ck("timed wait", pthread_cond_timedwait(&cv, &m, &b) == ETIMEDOUT); pthread_mutex_unlock(&m);
    int p[2]; char s[64] = ""; pipe(p); pid_t c = fork(); if (!c) { dup2(p[1], 1); close(p[0]); execl("/proc/self/exe", argv[0], "child", "hello", (char*)0); _exit(1); } close(p[1]); int st; ssize_t n = read(p[0], s, 63); waitpid(c, &st, 0); ck("fork, exec, pipe, exit code", n > 0 && !strcmp(s, "child says hello\n") && WEXITSTATUS(st) == 7);
    signal(SIGUSR1, on); raise(SIGUSR1); ck("signals", got == SIGUSR1);
    int e = epoll_create1(0), v = eventfd(0, EFD_NONBLOCK), f = timerfd_create(CLOCK_MONOTONIC, 0); struct itimerspec it = {{0, 0}, {0, 30000000}}; timerfd_settime(f, 0, &it, 0); struct epoll_event ev = {.events = EPOLLIN, .data.fd = v}, out[4]; epoll_ctl(e, EPOLL_CTL_ADD, v, &ev); ev.data.fd = f; epoll_ctl(e, EPOLL_CTL_ADD, f, &ev);
    clock_gettime(CLOCK_MONOTONIC, &a); n = epoll_wait(e, out, 4, 1000); clock_gettime(CLOCK_MONOTONIC, &b); long ms = (b.tv_sec - a.tv_sec) * 1000 + (b.tv_nsec - a.tv_nsec) / 1000000; unsigned long k = 0; read(f, &k, 8); ck("epoll and timerfd", n == 1 && out[0].data.fd == f && k == 1 && ms >= 20 && ms < 200);
    k = 3; write(v, &k, 8); ck("eventfd", epoll_wait(e, out, 4, 100) == 1 && out[0].data.fd == v);
    int fd = memfd_create("x", MFD_CLOEXEC); ftruncate(fd, 8192); char* q = mmap(0, 8192, 3, MAP_SHARED, fd, 0); strcpy(q + 5000, "shared"); pread(fd, s, 7, 5000); ck("memfd", !strcmp(s, "shared")); munmap(q, 8192);
    int sv[2]; ck("socketpair", !socketpair(AF_UNIX, SOCK_STREAM, 0, sv)); struct iovec io = {"z", 1}; union { char b[CMSG_SPACE(4)]; struct cmsghdr h; } u; memset(&u, 0, sizeof u); struct msghdr mh = {.msg_iov = &io, .msg_iovlen = 1, .msg_control = u.b, .msg_controllen = sizeof u.b}; struct cmsghdr* h = CMSG_FIRSTHDR(&mh); h->cmsg_level = SOL_SOCKET; h->cmsg_type = SCM_RIGHTS; h->cmsg_len = CMSG_LEN(4); memcpy(CMSG_DATA(h), &fd, 4); n = sendmsg(sv[0], &mh, 0);
    char z; struct iovec ii = {&z, 1}; memset(&u, 0xff, sizeof u); mh.msg_iov = &ii; mh.msg_controllen = sizeof u.b; n = recvmsg(sv[1], &mh, 0); h = CMSG_FIRSTHDR(&mh); int fd2 = -1; if (h) memcpy(&fd2, CMSG_DATA(h), 4); memset(s, 0, 9); ck("descriptor through a socket", n == 1 && fd2 > 0 && h->cmsg_len == CMSG_LEN(4) && pread(fd2, s, 7, 5000) == 7 && !strcmp(s, "shared"));
    shutdown(sv[0], SHUT_WR); n = read(sv[1], s, 1); write(sv[1], "back", 5); memset(s, 0, 9); ck("one direction of a socket closed", n == 0 && read(sv[0], s, 5) == 5 && !strcmp(s, "back"));
    FILE* o = fopen("/tmp/lxt.txt", "w"); ck("file for writing", o != 0); if (o) { for (int i = 0; i < 5000; i++) fprintf(o, "line %d\n", i); fclose(o); struct stat sb; stat("/tmp/lxt.txt", &sb); o = fopen("/tmp/lxt.txt", "r"); int lines = 0; while (fgets(s, 64, o)) lines++; fclose(o); ck("file contents", lines == 5000 && sb.st_size == 48890); unlink("/tmp/lxt.txt"); ck("unlink", access("/tmp/lxt.txt", F_OK)); }
    char* big = malloc(200 << 20); ck("200 MiB of memory", big != 0); if (big) { for (size_t i = 0; i < 200UL << 20; i += 4096) big[i] = (char)(i >> 12); ok = 1; for (size_t i = 0; i < 200UL << 20; i += 4096) ok &= big[i] == (char)(i >> 12); ck("its contents", ok); free(big); }
    clock_gettime(CLOCK_MONOTONIC, &a); for (int i = 0; i < 100000; i++) (void)getppid(); clock_gettime(CLOCK_MONOTONIC, &b); printf("system call: %ld ns\n", ((b.tv_sec - a.tv_sec) * 1000000000 + b.tv_nsec - a.tv_nsec) / 100000);
    printf("%d failed\n", bad); return bad;
}
