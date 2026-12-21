/* Downloading a file over https (download.h). */
#include "download.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* download_peek: the first bytes of a download kept here (per thread: the store may be downloading meanwhile) */
static __thread unsigned char* t_peek; static __thread size_t t_peek_n, t_peek_got;
static void keep_peek(const void* b, size_t k) {
    if (!t_peek || t_peek_got >= t_peek_n) return;
    size_t c = t_peek_n - t_peek_got < k ? t_peek_n - t_peek_got : k;
    memcpy(t_peek + t_peek_got, b, c); t_peek_got += c;
}
static int peek_enough(unsigned long long got, unsigned long long total, void* u) { (void)got; (void)total; (void)u; return t_peek_got >= t_peek_n; }

/* ---------------------------------------------------------------- share links */
static int copy_id(const char* p, char* id, size_t n) {           /* a Drive file id: letters, digits, - and _ */
    size_t k = 0;
    while (p[k] && k + 1 < n && ((p[k] >= 'A' && p[k] <= 'Z') || (p[k] >= 'a' && p[k] <= 'z') || (p[k] >= '0' && p[k] <= '9') || p[k] == '-' || p[k] == '_')) { id[k] = p[k]; k++; }
    id[k] = 0;
    return k >= 10;
}
void download_direct_link(const char* link, char* out, size_t n) {
    char id[128];
    const char* d = strstr(link, "drive.google.com/");
    if (d) {
        const char* p = strstr(d, "/file/d/");
        if (p) p += 8;
        else if ((p = strstr(d, "id="))) p += 3;
        if (p && copy_id(p, id, sizeof id)) {
            /* the file itself, past the "can't scan it for viruses" page that big files get */
            snprintf(out, n, "https://drive.usercontent.google.com/download?id=%s&export=download&confirm=t", id);
            return;
        }
    }
    if (strstr(link, "dropbox.com/")) {
        snprintf(out, n, "%s", link);
        char* q = strstr(out, "dl=0");
        if (q) q[3] = '1';
        else if (!strstr(out, "dl=1")) snprintf(out + strlen(out), n - strlen(out), "%sdl=1", strchr(out, '?') ? "&" : "?");
        return;
    }
    snprintf(out, n, "%s", link);
}

/* ---------------------------------------------------------------- the URL */
typedef struct { int https; char host[256]; int port; char path[2048]; } Url;
static int parse_url(const char* u, Url* o) {
    memset(o, 0, sizeof *o);
    if (!strncmp(u, "https://", 8)) { o->https = 1; u += 8; o->port = 443; }
    else if (!strncmp(u, "http://", 7)) { u += 7; o->port = 80; }
    else return 0;
    size_t h = strcspn(u, ":/?#");
    if (!h || h >= sizeof o->host) return 0;
    memcpy(o->host, u, h); o->host[h] = 0; u += h;
    if (*u == ':') { o->port = atoi(u + 1); u += 1 + strspn(u + 1, "0123456789"); }
    if (o->port <= 0 || o->port > 65535) return 0;
    snprintf(o->path, sizeof o->path, "%s", *u == '/' ? u : "/");
    if (*u == '?') snprintf(o->path, sizeof o->path, "/%s", u);
    char* f = strchr(o->path, '#'); if (f) *f = 0;
    return 1;
}

static int finish(FILE* f, const char* part, const char* path, int ok) {
    if (f && fclose(f) != 0) ok = 0;
    if (!ok) { remove(part); return 0; }
    remove(path);
    return rename(part, path) == 0;
}

#ifdef _WIN32
/* ---------------------------------------------------------------- Windows: WinHTTP (follows redirects itself) */
#include <windows.h>
#include <winhttp.h>

int download_file(const char* url, const char* path, unsigned long long max,
                  int (*progress)(unsigned long long, unsigned long long, void*), void* user, char* why, size_t wn) {
    Url u;
    if (!parse_url(url, &u)) { snprintf(why, wn, "that isn't a web address"); return 0; }
    wchar_t host[256], wpath[2048];
    MultiByteToWideChar(CP_UTF8, 0, u.host, -1, host, 256);
    MultiByteToWideChar(CP_UTF8, 0, u.path, -1, wpath, 2048);
    char part[600]; snprintf(part, sizeof part, "%s.part", path);
    int ok = 0; FILE* f = NULL;
    HINTERNET s = WinHttpOpen(L"dqix-enhanced", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    HINTERNET c = NULL, r = NULL;
    if (!s) { snprintf(why, wn, "no internet access (WinHTTP %lu)", GetLastError()); goto done; }
    WinHttpSetTimeouts(s, 10000, 10000, 20000, 60000);
    c = WinHttpConnect(s, host, (INTERNET_PORT)u.port, 0);
    if (!c) { snprintf(why, wn, "can't reach %s (%lu)", u.host, GetLastError()); goto done; }
    r = WinHttpOpenRequest(c, L"GET", wpath, NULL, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, u.https ? WINHTTP_FLAG_SECURE : 0);
    if (!r || !WinHttpSendRequest(r, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) || !WinHttpReceiveResponse(r, NULL)) {
        snprintf(why, wn, "can't reach %s (are you online? error %lu)", u.host, GetLastError()); goto done;
    }
    DWORD code = 0, sz = sizeof code;
    WinHttpQueryHeaders(r, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX, &code, &sz, WINHTTP_NO_HEADER_INDEX);
    if (code != 200) { snprintf(why, wn, code == 404 ? "the file isn't there any more (404)" : code == 403 ? "the file isn't shared with everyone (403)" : "the server answered %lu", code); goto done; }
    wchar_t lenw[32]; DWORD ls = sizeof lenw; unsigned long long total = 0;
    if (WinHttpQueryHeaders(r, WINHTTP_QUERY_CONTENT_LENGTH, WINHTTP_HEADER_NAME_BY_INDEX, lenw, &ls, WINHTTP_NO_HEADER_INDEX)) total = _wcstoui64(lenw, NULL, 10);
    if (max && total > max) { snprintf(why, wn, "the file is too big (%llu MB)", total >> 20); goto done; }
    f = fopen(part, "wb");
    if (!f) { snprintf(why, wn, "can't write %s", part); goto done; }
    unsigned long long got = 0; char buf[1 << 16];
    for (;;) {
        DWORD avail = 0, rd = 0;
        if (!WinHttpQueryDataAvailable(r, &avail)) { snprintf(why, wn, "the download broke off (%lu)", GetLastError()); goto done; }
        if (!avail) break;
        if (avail > sizeof buf) avail = sizeof buf;
        if (!WinHttpReadData(r, buf, avail, &rd)) { snprintf(why, wn, "the download broke off (%lu)", GetLastError()); goto done; }
        if (fwrite(buf, 1, rd, f) != rd) { snprintf(why, wn, "the disk is full?"); goto done; }
        keep_peek(buf, rd);
        got += rd;
        if (max && got > max) { snprintf(why, wn, "the file is too big"); goto done; }
        if (progress && progress(got, total, user)) { snprintf(why, wn, "stopped"); goto done; }
    }
    if (total && got != total) { snprintf(why, wn, "the download broke off"); goto done; }
    ok = 1;
done:
    if (r) WinHttpCloseHandle(r);
    if (c) WinHttpCloseHandle(c);
    if (s) WinHttpCloseHandle(s);
    ok = finish(f, part, path, ok) && ok;
    if (!ok && f == NULL) remove(part);
    return ok;
}
#else
/* ---------------------------------------------------------------- elsewhere: a socket, TLS (relay_tls.c), HTTP/1.1 */
#include "relay_tls.h"
#include <netdb.h>
#include <unistd.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <strings.h>

typedef struct { int fd; TlsConn* t; char buf[16384]; size_t at, n; } Conn;
static int c_fill(Conn* c) {
    c->at = 0;
    int r = c->t ? tls_read(c->t, c->buf, sizeof c->buf) : (int)recv(c->fd, c->buf, sizeof c->buf, 0);
    c->n = r > 0 ? (size_t)r : 0;
    return r > 0;
}
static int c_getc(Conn* c) { if (c->at >= c->n && !c_fill(c)) return -1; return (unsigned char)c->buf[c->at++]; }
static int c_line(Conn* c, char* out, size_t n) {                 /* a line without its CR LF; 0: the end */
    size_t k = 0; int ch;
    while ((ch = c_getc(c)) >= 0 && ch != '\n') if (ch != '\r' && k + 1 < n) out[k++] = (char)ch;
    out[k] = 0;
    return ch >= 0 || k;
}
static size_t c_read(Conn* c, char* out, size_t n) {
    if (c->at >= c->n && !c_fill(c)) return 0;
    size_t k = c->n - c->at < n ? c->n - c->at : n;
    memcpy(out, c->buf + c->at, k); c->at += k;
    return k;
}
static void c_close(Conn* c) { if (c->t) tls_free(c->t); if (c->fd >= 0) close(c->fd); c->t = NULL; c->fd = -1; }

static int c_open(Conn* c, const Url* u, char* why, size_t wn) {
    memset(c, 0, sizeof *c); c->fd = -1;
    struct addrinfo hint = { 0 }, *res = NULL; hint.ai_socktype = SOCK_STREAM;
    char port[8]; snprintf(port, sizeof port, "%d", u->port);
    if (getaddrinfo(u->host, port, &hint, &res) || !res) { snprintf(why, wn, "can't find %s (are you online?)", u->host); return 0; }
    for (struct addrinfo* a = res; a && c->fd < 0; a = a->ai_next) {
        int fd = socket(a->ai_family, a->ai_socktype, a->ai_protocol);
        if (fd < 0) continue;
        struct timeval tv = { 20, 0 };
        setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv); setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof tv);
        if (connect(fd, a->ai_addr, a->ai_addrlen) == 0) c->fd = fd; else close(fd);
    }
    freeaddrinfo(res);
    if (c->fd < 0) { snprintf(why, wn, "can't reach %s", u->host); return 0; }
    if (u->https && !(c->t = tls_connect(c->fd, u->host, why, wn))) { c_close(c); return 0; }
    return 1;
}
static int c_send(Conn* c, const char* s) {
    size_t n = strlen(s);
    if (c->t) return tls_write(c->t, s, n);
    while (n) { ssize_t w = send(c->fd, s, n, 0); if (w <= 0) return 0; s += w; n -= (size_t)w; }
    return 1;
}

int download_file(const char* url, const char* path, unsigned long long max,
                  int (*progress)(unsigned long long, unsigned long long, void*), void* user, char* why, size_t wn) {
    char cur[2400]; snprintf(cur, sizeof cur, "%s", url);
    char part[600]; snprintf(part, sizeof part, "%s.part", path);
    for (int hop = 0; hop < 8; hop++) {
        Url u;
        if (!parse_url(cur, &u)) { snprintf(why, wn, "that isn't a web address"); return 0; }
        Conn c;
        if (!c_open(&c, &u, why, wn)) return 0;
        char req[3000];
        snprintf(req, sizeof req, "GET %s HTTP/1.1\r\nHost: %s\r\nUser-Agent: dqix-enhanced\r\nAccept: */*\r\nConnection: close\r\n\r\n", u.path, u.host);
        if (!c_send(&c, req)) { snprintf(why, wn, "the connection to %s broke", u.host); c_close(&c); return 0; }
        char line[2600]; int code = 0, chunked = 0; unsigned long long total = 0; char loc[2400] = "";
        if (!c_line(&c, line, sizeof line) || sscanf(line, "HTTP/%*d.%*d %d", &code) != 1) { snprintf(why, wn, "%s didn't answer properly", u.host); c_close(&c); return 0; }
        while (c_line(&c, line, sizeof line) && line[0]) {
            if (!strncasecmp(line, "Content-Length:", 15)) total = strtoull(line + 15, NULL, 10);
            else if (!strncasecmp(line, "Transfer-Encoding:", 18) && strstr(line + 18, "chunked")) chunked = 1;
            else if (!strncasecmp(line, "Location:", 9)) { const char* v = line + 9; while (*v == ' ') v++; snprintf(loc, sizeof loc, "%s", v); }
        }
        if (code == 301 || code == 302 || code == 303 || code == 307 || code == 308) {
            c_close(&c);
            if (!loc[0]) { snprintf(why, wn, "%s sent us on without saying where", u.host); return 0; }
            if (loc[0] == '/') snprintf(cur, sizeof cur, "%s://%s:%d%s", u.https ? "https" : "http", u.host, u.port, loc);
            else snprintf(cur, sizeof cur, "%s", loc);
            continue;
        }
        if (code != 200) {
            snprintf(why, wn, code == 404 ? "the file isn't there any more (404)" : code == 403 ? "the file isn't shared with everyone (403)" : "the server answered %d", code);
            c_close(&c); return 0;
        }
        if (max && total > max) { snprintf(why, wn, "the file is too big (%llu MB)", total >> 20); c_close(&c); return 0; }
        FILE* f = fopen(part, "wb");
        if (!f) { snprintf(why, wn, "can't write %s", part); c_close(&c); return 0; }
        unsigned long long got = 0; int ok = 1; char buf[1 << 15];
        for (;;) {
            unsigned long long want = ~0ull;
            if (chunked) {
                if (!c_line(&c, line, sizeof line)) { ok = 0; break; }
                want = strtoull(line, NULL, 16);
                if (!want) break;                                    /* the last chunk */
            }
            while (want) {
                size_t k = c_read(&c, buf, want < sizeof buf ? (size_t)want : sizeof buf);
                if (!k) { if (!chunked && (!total || got == total)) want = 0; else ok = 0; break; }
                if (fwrite(buf, 1, k, f) != k) { ok = 0; snprintf(why, wn, "the disk is full?"); break; }
                keep_peek(buf, k);
                got += k; if (want != ~0ull) want -= k;
                if (max && got > max) { ok = 0; snprintf(why, wn, "the file is too big"); break; }
                if (progress && progress(got, total, user)) { ok = 0; snprintf(why, wn, "stopped"); break; }
            }
            if (!ok || !chunked) break;
            c_line(&c, line, sizeof line);                         /* the CR LF after a chunk */
        }
        if (ok && total && got != total) { ok = 0; snprintf(why, wn, "the download broke off"); }
        if (!ok && !why[0]) snprintf(why, wn, "the download broke off");
        c_close(&c);
        return finish(f, part, path, ok) && ok;
    }
    snprintf(why, wn, "too many redirections");
    return 0;
}
#endif

int download_peek(const char* url, const char* tmp, unsigned char* first, size_t n, char* why, size_t wn) {
    t_peek = first; t_peek_n = n; t_peek_got = 0;
    char w2[200] = "";
    int ok = download_file(url, tmp, 0, peek_enough, NULL, w2, sizeof w2);
    size_t got = t_peek_got;
    t_peek = NULL;
    remove(tmp);
    if (ok || got >= n) return (int)got;
    snprintf(why, wn, "%s", w2[0] ? w2 : "it couldn't be reached");
    return got ? (int)got : -1;
}
