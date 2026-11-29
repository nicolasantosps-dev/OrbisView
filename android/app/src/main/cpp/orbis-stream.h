#ifndef ORBIS_STREAM_H
#define ORBIS_STREAM_H

#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <pthread.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <netinet/in.h>
#include <android/log.h>

#define ORBIS_TAG "OrbisView"
#define ORBIS_PORT 8090

static uint64_t orbis_samples = 0;
static uint64_t orbis_bytes = 0;

static pthread_once_t orbis_once = PTHREAD_ONCE_INIT;

static void *orbis_server(void *arg)
{
    int server = socket(AF_INET, SOCK_STREAM, 0);

    if (server < 0)
        return NULL;

    int opt = 1;

    setsockopt(server, SOL_SOCKET,
        SO_REUSEADDR, &opt, sizeof(opt));

    struct sockaddr_in addr;

    memset(&addr, 0, sizeof(addr));

    addr.sin_family = AF_INET;
    addr.sin_port = htons(ORBIS_PORT);
    addr.sin_addr.s_addr = htonl(INADDR_ANY);

    if (bind(server,
        (struct sockaddr *)&addr,
        sizeof(addr)) < 0)
    {
        close(server);
        return NULL;
    }

    if (listen(server, 4) < 0)
    {
        close(server);
        return NULL;
    }

    __android_log_print(
        ANDROID_LOG_INFO,
        ORBIS_TAG,
        "HTTP server started on port 8090");

    while (1)
    {
        int client = accept(server, NULL, NULL);

        if (client < 0)
            continue;

        struct timeval timeout = {2, 0};

        setsockopt(client, SOL_SOCKET,
            SO_RCVTIMEO, &timeout, sizeof(timeout));

        setsockopt(client, SOL_SOCKET,
            SO_SNDTIMEO, &timeout, sizeof(timeout));

        char request[1024];

        if (recv(client, request,
            sizeof(request), 0) <= 0)
        {
            close(client);
            continue;
        }

        uint64_t samples = __atomic_load_n(
            &orbis_samples, __ATOMIC_RELAXED);

        uint64_t bytes = __atomic_load_n(
            &orbis_bytes, __ATOMIC_RELAXED);

        char html[4096];

        snprintf(html, sizeof(html),
            "<!DOCTYPE html>"
            "<html><head>"
            "<meta name='viewport' "
            "content='width=device-width,initial-scale=1'>"
            "<meta http-equiv='refresh' content='2'>"
            "<title>OrbisView</title>"
            "<style>"
            "body{background:#101014;color:white;"
            "font-family:Arial;text-align:center;padding:30px}"
            "h1{color:#a970ff}"
            ".panel{background:#202027;padding:24px;"
            "border-radius:16px;max-width:400px;margin:auto}"
            ".status{color:#43e68b}"
            "</style></head><body>"
            "<h1>ORBISVIEW</h1>"
            "<div class='panel'>"
            "<p class='status'>SERVER ONLINE</p>"
            "<p>Video samples: %llu</p>"
            "<p>Received: %.2f MB</p>"
            "<p>Video Capture Test</p>"
            "<p>Version 0.3</p>"
            "</div></body></html>",
            (unsigned long long)samples,
            (double)bytes / 1048576.0);

        char header[512];

        snprintf(header, sizeof(header),
            "HTTP/1.1 200 OK\r\n"
            "Content-Type: text/html; charset=utf-8\r\n"
            "Content-Length: %zu\r\n"
            "Cache-Control: no-store\r\n"
            "Connection: close\r\n\r\n",
            strlen(html));

        send(client, header,
            strlen(header), MSG_NOSIGNAL);

        send(client, html,
            strlen(html), MSG_NOSIGNAL);

        close(client);
    }

    return NULL;
}

static void orbis_start_server(void)
{
    pthread_t thread;

    if (pthread_create(
        &thread, NULL, orbis_server, NULL) == 0)
    {
        pthread_detach(thread);
    }
}

static inline void orbis_stream_push(
    const uint8_t *data,
    size_t size)
{
    if (!data || size == 0)
        return;

    __atomic_add_fetch(
        &orbis_samples, 1, __ATOMIC_RELAXED);

    __atomic_add_fetch(
        &orbis_bytes, size, __ATOMIC_RELAXED);

    pthread_once(
        &orbis_once, orbis_start_server);
}

#endif
