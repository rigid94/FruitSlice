// fake_dominos.c - see fake_dominos.h
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <unistd.h>
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include "fake_dominos.h"

struct fake_dominos fake = {.price_file = "price.json", .place_file = "price.json", .track_file = "track_make.json"};
static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;

static void send_all(int fd, const char *p, size_t n) { while (n) { ssize_t k = send(fd, p, n, 0); if (k <= 0) return; p += k; n -= (size_t)k; } }
static void answer(int fd, const char *body, size_t n) {
    char h[160]; int k = snprintf(h, sizeof h, "HTTP/1.1 200 OK\r\nContent-Type: application/json\r\nContent-Length: %zu\r\nConnection: close\r\n\r\n", n);
    send_all(fd, h, (size_t)k); send_all(fd, body, n);
}
static void answer_file(int fd, const char *name) {
    char path[160]; snprintf(path, sizeof path, "testdata/%s", name);
    FILE *f = fopen(path, "rb");
    if (!f) { const char *e = "HTTP/1.1 500 no such test file\r\nContent-Length: 0\r\nConnection: close\r\n\r\n"; send_all(fd, e, strlen(e)); return; }
    fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET);
    char *b = malloc((size_t)n + 1); size_t got = fread(b, 1, (size_t)n, f); fclose(f);
    answer(fd, b, got); free(b);
}

static void *serve(void *arg) {
    int fd = (int)(long)arg; size_t cap = 65536, n = 0; char *req = malloc(cap + 1), *end = NULL;
    while (!end && n < cap) { ssize_t k = recv(fd, req + n, cap - n, 0); if (k <= 0) break; n += (size_t)k; req[n] = 0; end = strstr(req, "\r\n\r\n"); }
    if (end) {
        size_t hl = (size_t)(end + 4 - req), clen = 0; char *cl = strcasestr(req, "Content-Length:");
        if (cl && cl < end) clen = (size_t)atol(cl + 15);
        while (n < hl + clen && n < cap) { ssize_t k = recv(fd, req + n, cap - n, 0); if (k <= 0) break; n += (size_t)k; req[n] = 0; }
        const char *body = req + hl; char line[1024]; size_t ll = strcspn(req, "\r\n"); if (ll >= sizeof line) ll = sizeof line - 1;
        memcpy(line, req, ll); line[ll] = 0;
        pthread_mutex_lock(&mu);
        if (strstr(line, "GET /power/store-locator")) {
            fake.n_locator++; snprintf(fake.last_locator, sizeof fake.last_locator, "%s", line);
            answer_file(fd, fake.no_store ? "locator.json" : "locator_street.json");
        }
        else if (strstr(line, "GET /power/store/") && strstr(line, "/profile")) answer_file(fd, "profile.json");
        else if (strstr(line, "GET /power/store/") && strstr(line, "/menu")) { fake.n_menu++; answer_file(fd, "menu.json"); }
        else if (strstr(line, "POST /power/price-order")) { fake.n_price++; snprintf(fake.last_price, sizeof fake.last_price, "%s", body); answer_file(fd, fake.price_file); }
        else if (strstr(line, "POST /power/place-order")) {
            fake.n_place++; snprintf(fake.last_place, sizeof fake.last_place, "%s", body);
            if (!fake.place_drop) answer_file(fd, fake.place_file);
        }
        else if (strstr(line, "GET /tracker-presentation-service/v2/orders?phonenumber=")) {
            fake.n_track++; snprintf(fake.last_track_headers, sizeof fake.last_track_headers, "%.*s", (int)(hl < 1000 ? hl : 1000), req);
            if (fake.track_none) answer(fd, "[]", 2); else answer_file(fd, "track_list.json");
        }
        else if (strstr(line, "GET /tracker-presentation-service/v2/orders/stores/")) answer_file(fd, fake.track_file);
        else { const char *e = "HTTP/1.1 404 Not Found\r\nContent-Length: 0\r\nConnection: close\r\n\r\n"; send_all(fd, e, strlen(e)); }
        pthread_mutex_unlock(&mu);
    }
    free(req); shutdown(fd, SHUT_RDWR); close(fd);
    return NULL;
}
static void *acceptor(void *arg) {
    int ls = (int)(long)arg;
    for (;;) {
        int fd = accept(ls, NULL, NULL); if (fd < 0) break;
        pthread_t t; pthread_attr_t at; pthread_attr_init(&at); pthread_attr_setdetachstate(&at, PTHREAD_CREATE_DETACHED);
        if (pthread_create(&t, &at, serve, (void *)(long)fd)) close(fd);
        pthread_attr_destroy(&at);
    }
    return NULL;
}
int fake_start(void) {
    int ls = socket(AF_INET, SOCK_STREAM, 0); if (ls < 0) return -1;
    struct sockaddr_in a = {0}; a.sin_family = AF_INET; a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    socklen_t al = sizeof a;
    if (bind(ls, (struct sockaddr *)&a, sizeof a) || listen(ls, 16) || getsockname(ls, (struct sockaddr *)&a, &al)) { close(ls); return -1; }
    pthread_t t; if (pthread_create(&t, NULL, acceptor, (void *)(long)ls)) { close(ls); return -1; }
    pthread_detach(t);
    return ntohs(a.sin_port);
}
