/*
 * nettest.c - sockets: checks of SpriNT's net.c with programs' own calls (MiNTLib)
 *
 * SpriNT. Copyright (C) 2026 Frank C. Bullen. GPL version 2 or later.
 *
 * With a line "host port path" in NETTEST.ARG it fetches that from a web server, too.
 * Results also go to NETTEST.TXT.
 */
#include <errno.h>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#include <mint/mintbind.h>

static FILE *out;
static int good, bad;

static void say(int ok, const char *what)
{
    if (ok) good++; else bad++;
    printf("%s %s", ok ? "PASS" : "FAIL", what);
    fprintf(out, "%s %s", ok ? "PASS" : "FAIL", what);
    if (!ok) {
        printf(" (%s)", strerror(errno));
        fprintf(out, " (%d %s)", errno, strerror(errno));
    }
    printf("\n");
    fprintf(out, "\n");
    fflush(out);
}

static struct sockaddr_in at(const char *ip, int port)
{
    struct sockaddr_in a;

    memset(&a, 0, sizeof(a));
    a.sin_family = AF_INET;
    a.sin_port = htons(port);
    a.sin_addr.s_addr = inet_addr(ip);
    return a;
}

static double now(void)
{
    struct timeval t;

    gettimeofday(&t, NULL);
    return t.tv_sec + t.tv_usec / 1e6;
}

static int serve(int *port)
{
    struct sockaddr_in a = at("127.0.0.1", 0);
    socklen_t l = sizeof(a);
    int s = socket(AF_INET, SOCK_STREAM, 0);

    if (s < 0 || bind(s, (struct sockaddr *)&a, sizeof(a)) || listen(s, 3)
        || getsockname(s, (struct sockaddr *)&a, &l))
        return -1;
    *port = ntohs(a.sin_port);
    return s;
}

static void local(void)
{
    static char big[20000], back[20000];
    struct sockaddr_in a, b;
    struct timeval tv;
    socklen_t l;
    int s, c, d, port, i, n, r, st, v;
    fd_set set;
    double t;
    pid_t p;

    s = serve(&port);
    say(s >= 0 && port, "a server: socket, bind, listen, getsockname");
    FD_ZERO(&set); FD_SET(s, &set);
    tv.tv_sec = 0; tv.tv_usec = 300000;
    t = now();
    r = select(s + 1, &set, NULL, NULL, &tv);
    t = now() - t;
    say(r == 0 && t > 0.2 && t < 1.0, "select waits for its time when nobody comes");

    p = fork();
    if (p == 0) {                       /* the other side: sends everything back */
        a = at("127.0.0.1", port);
        c = socket(AF_INET, SOCK_STREAM, 0);
        if (connect(c, (struct sockaddr *)&a, sizeof(a)))
            _exit(1);
        while ((n = read(c, back, sizeof(back))) > 0)
            if (write(c, back, n) != n)
                _exit(2);
        _exit(n ? 3 : 0);
    }
    l = sizeof(b);
    c = accept(s, (struct sockaddr *)&b, &l);
    say(c >= 0 && l == 16 && b.sin_addr.s_addr == inet_addr("127.0.0.1"), "accept waits, and knows who it is");
    for (i = 0; i < (int)sizeof(big); i++)
        big[i] = i * 7 + (i >> 8);
    r = write(c, big, sizeof(big));
    for (n = 0; n < (int)sizeof(back); n += v)
        if ((v = read(c, back + n, sizeof(back) - n)) <= 0)
            break;
    say(r == (int)sizeof(big) && n == r && !memcmp(big, back, n), "20000 bytes there and back");
    fcntl(c, F_SETFL, O_NONBLOCK);
    r = read(c, back, 10);
    say(r < 0 && errno == EAGAIN, "O_NONBLOCK: read returns EAGAIN");
    fcntl(c, F_SETFL, 0);
    r = shutdown(c, 1);
    n = read(c, back, 10);
    say(!r && n == 0, "shutdown, and the end of the other side");
    waitpid(p, &st, 0);
    say(st == 0, "the other program saw all of it, too");
    close(c); close(s);

    a = at("127.0.0.1", port);          /* nobody there now */
    c = socket(AF_INET, SOCK_STREAM, 0);
    r = connect(c, (struct sockaddr *)&a, sizeof(a));
    say(r < 0 && errno == ECONNREFUSED, "connect to nobody: refused");
    close(c);

    /* without waiting, as programs with a window do it */
    s = serve(&port);
    a = at("127.0.0.1", port);
    c = socket(AF_INET, SOCK_STREAM, 0);
    fcntl(c, F_SETFL, O_NONBLOCK);
    r = connect(c, (struct sockaddr *)&a, sizeof(a));
    if (r < 0 && errno == EINPROGRESS) {
        FD_ZERO(&set); FD_SET(c, &set);
        tv.tv_sec = 2; tv.tv_usec = 0;
        r = select(c + 1, NULL, &set, NULL, &tv) == 1 ? 0 : -1;
    }
    l = sizeof(v); v = -1;
    say(!r && !getsockopt(c, SOL_SOCKET, SO_ERROR, &v, &l) && v == 0, "connect without waiting, then select");
    d = accept(s, NULL, NULL);
    p = fork();
    if (p == 0) {
        Fselect(300, 0, 0, 0);
        send(d, "x", 1, 0);
        _exit(0);
    }
    FD_ZERO(&set); FD_SET(c, &set);
    tv.tv_sec = 3; tv.tv_usec = 0;
    t = now();
    r = select(c + 1, &set, NULL, NULL, &tv);
    t = now() - t;
    say(r == 1 && FD_ISSET(c, &set) && t < 1.5 && read(c, back, 9) == 1, "select wakes when something comes");
    waitpid(p, &st, 0);
    signal(SIGPIPE, SIG_IGN);
    close(d);
    Fselect(50, 0, 0, 0);
    fcntl(c, F_SETFL, 0);
    write(c, big, 100);
    Fselect(50, 0, 0, 0);
    r = write(c, big, 100);
    say(r < 0 && (errno == EPIPE || errno == ECONNRESET), "writing to one that has gone");
    close(c); close(s);

    /* datagrams */
    s = socket(AF_INET, SOCK_DGRAM, 0);
    c = socket(AF_INET, SOCK_DGRAM, 0);
    a = at("127.0.0.1", 0);
    r = bind(s, (struct sockaddr *)&a, sizeof(a));
    l = sizeof(a);
    getsockname(s, (struct sockaddr *)&a, &l);
    n = sendto(c, "hello", 5, 0, (struct sockaddr *)&a, sizeof(a));
    l = sizeof(b);
    r = recvfrom(s, back, 100, 0, (struct sockaddr *)&b, &l);
    say(n == 5 && r == 5 && !memcmp(back, "hello", 5) && b.sin_port, "datagrams");
    tv.tv_sec = 0; tv.tv_usec = 200000;
    setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
    t = now();
    r = recv(s, back, 100, 0);
    t = now() - t;
    say(r < 0 && errno == EAGAIN && t < 1.0, "SO_RCVTIMEO");
    close(s); close(c);
}

/* the first MiNT-Net's way */
static void old(void)
{
    struct { short cmd, domain, type, protocol; } sk = { 0, 2, 1, 0 };
    struct { short cmd; void *addr; short len; } cn;
    struct { short cmd; const void *buf; long n; short flags; } sd = { 8, "old", 3, 0 };
    struct sockaddr_in a;
    char b[10];
    int s, c, port;
    long h, r;

    s = serve(&port);
    h = Fopen("U:\\DEV\\SOCKET", 2);
    say(h > 0 && Fcntl((short)h, (long)&sk, ('S' << 8) | 100) == 0, "U:\\DEV\\SOCKET");
    a = at("127.0.0.1", port);
    cn.cmd = 5; cn.addr = &a; cn.len = 16;
    r = Fcntl((short)h, (long)&cn, ('S' << 8) | 100);
    c = accept(s, NULL, NULL);
    if (!r)
        r = Fcntl((short)h, (long)&sd, ('S' << 8) | 100);
    say(r == 3 && read(c, b, 10) == 3 && !memcmp(b, "old", 3), "connect and send that way");
    Fclose((short)h);
    say(read(c, b, 10) == 0, "Fclose ends it");
    close(c); close(s);
}

static void web(const char *host, int port, const char *path)
{
    struct hostent *h = gethostbyname(host);
    struct sockaddr_in a;
    static char b[32768];
    long all = 0;
    unsigned long sum = 0;
    int s, n, i, body = 0;
    double t;
    char *e;

    say(h && h->h_length == 4, "gethostbyname");
    if (!h)
        return;
    a = at("0.0.0.0", port);
    memcpy(&a.sin_addr, h->h_addr, 4);
    s = socket(AF_INET, SOCK_STREAM, 0);
    say(!connect(s, (struct sockaddr *)&a, sizeof(a)), inet_ntoa(a.sin_addr));
    n = sprintf(b, "GET %s HTTP/1.0\r\nHost: %s\r\n\r\n", path, host);
    write(s, b, n);
    t = now();
    while ((n = read(s, b, sizeof(b) - 1)) > 0) {
        i = 0;
        if (!body) {
            b[n] = 0;
            e = strstr(b, "\r\n\r\n");
            if (!e)
                continue;
            i = e + 4 - b;
            body = 1;
            printf("%.40s\n", b);
        }
        for (all += n - i; i < n; i += 97)
            sum += (unsigned char)b[i];
    }
    t = now() - t;
    close(s);
    printf("%ld bytes, %.0f KB/s\n", all, t > 0 ? all / 1024 / t : 0.0);
    fprintf(out, "%ld bytes, %.0f KB/s, %.2f s\n", all, t > 0 ? all / 1024 / t : 0.0, t);
    say(body && all > 0, "a file from a web server");
}

int main(void)
{
    char host[80], path[120];
    int port;
    FILE *arg;
    struct hostent *h;
    int s;

    out = fopen("NETTEST.TXT", "w");
    if (!out)
        return 1;
    s = socket(AF_INET, SOCK_STREAM, 0);
    if (s < 0) {
        say(0, "there is no network here");
        return 1;
    }
    close(s);
    local();
    old();
    h = gethostbyname("localhost");
    say(h && !strcmp(inet_ntoa(*(struct in_addr *)h->h_addr), "127.0.0.1"), "gethostbyname(\"localhost\")");
    h = gethostbyname("no.such.name.invalid");
    say(!h && h_errno == HOST_NOT_FOUND, "a name that nobody has");
    arg = fopen("NETTEST.ARG", "r");
    if (arg) {
        if (fscanf(arg, "%79s %d %119s", host, &port, path) == 3)
            web(host, port, path);
        fclose(arg);
    }
    printf("DONE pass=%d fail=%d\n", good, bad);
    fprintf(out, "DONE pass=%d fail=%d\n", good, bad);
    fclose(out);
    return bad != 0;
}
