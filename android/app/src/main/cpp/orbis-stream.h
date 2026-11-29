#ifndef ORBIS_STREAM_H
#define ORBIS_STREAM_H

#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <pthread.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <netinet/in.h>
#include <android/log.h>

#define ORBIS_PORT 8090
#define ORBIS_MAX (2 * 1024 * 1024)

static pthread_once_t orbis_once = PTHREAD_ONCE_INIT;
static pthread_mutex_t orbis_lock = PTHREAD_MUTEX_INITIALIZER;

static uint8_t orbis_frame[ORBIS_MAX];
static size_t orbis_size = 0;
static uint64_t orbis_seq = 0;

static const char orbis_html[] =
"<!DOCTYPE html>"
"<html><head>"
"<meta name='viewport' content='width=device-width,initial-scale=1'>"
"<title>OrbisView</title>"
"<style>"
"body{margin:0;background:#101014;color:white;"
"font-family:Arial;text-align:center}"
"h1{color:#a970ff}"
"canvas{width:100%;max-width:1280px;background:black}"
"button{background:#9147ff;color:white;border:0;"
"padding:15px 30px;border-radius:12px;font-size:16px}"
"</style></head><body>"
"<h1>ORBISVIEW</h1>"
"<canvas id='screen'></canvas>"
"<p id='status'>Aguardando conexao</p>"
"<button onclick='start()'>Assistir gameplay</button>"
"<p>Experimental V0.4</p>"
"<script>"
"let running=false,decoder=null,last=0,ready=false;"
"let sps=null,pps=null,ts=0;"
"const status=document.getElementById('status');"
"const canvas=document.getElementById('screen');"
"const ctx=canvas.getContext('2d');"

"function units(b){"
"let a=[];"
"for(let i=0;i+3<b.length;i++){"
"if(b[i]===0&&b[i+1]===0){"
"if(b[i+2]===1){a.push([i,i+3]);i+=2;}"
"else if(b[i+2]===0&&b[i+3]===1){"
"a.push([i,i+4]);i+=3;}}}"
"return a.map((v,i)=>({"
"type:b[v[1]]&31,"
"data:b.slice(v[1],i+1<a.length?a[i+1][0]:b.length)"
"}));}"

"function hex(n){return n.toString(16).padStart(2,'0');}"

"function process(b){"
"let n=units(b);"
"for(let u of n){"
"if(u.type===7)sps=u.data;"
"if(u.type===8)pps=u.data;}"
"let key=n.some(u=>u.type===5);"
"if(!n.some(u=>u.type===1||u.type===5))return;"
"if(!ready){"
"if(!sps||!pps||!key||sps.length<4)return;"
"decoder.configure({"
"codec:'avc1.'+hex(sps[1])+hex(sps[2])+hex(sps[3]),"
"optimizeForLatency:true});"
"ready=true;}"
"if(key&&sps&&pps){"
"let out=new Uint8Array(8+sps.length+pps.length+b.length);"
"out.set([0,0,0,1],0);out.set(sps,4);"
"out.set([0,0,0,1],4+sps.length);"
"out.set(pps,8+sps.length);"
"out.set(b,8+sps.length+pps.length);b=out;}"
"decoder.decode(new EncodedVideoChunk({"
"type:key?'key':'delta',timestamp:ts+=16667,data:b}));"
"}"

"async function start(){"
"if(running)return;"
"if(!window.VideoDecoder){"
"status.textContent='WebCodecs indisponivel';return;}"
"running=true;"
"decoder=new VideoDecoder({"
"output:f=>{"
"canvas.width=f.displayWidth;"
"canvas.height=f.displayHeight;"
"ctx.drawImage(f,0,0);f.close();"
"status.textContent='TRANSMITINDO';},"
"error:e=>{ready=false;"
"status.textContent='Decoder: '+e.message;}"
"});"
"while(running){"
"try{"
"let r=await fetch('/frame',{cache:'no-store'});"
"let seq=Number(r.headers.get('X-Frame')||0);"
"if(r.ok&&seq!==last){"
"let b=new Uint8Array(await r.arrayBuffer());"
"if(last&&seq!==last+1){"
"if(decoder.state==='configured')decoder.reset();"
"ready=false;}"
"last=seq;"
"if(decoder.state==='closed'){"
"running=false;"
"status.textContent='Recarregue a pagina';break;}"
"process(b);}"
"}catch(e){status.textContent=e.message;}"
"await new Promise(r=>setTimeout(r,5));"
"}}"
"</script></body></html>";

static bool orbis_send(
    int fd, const void *data, size_t size)
{
    const uint8_t *p = data;

    while(size > 0)
    {
        ssize_t n = send(fd, p, size, MSG_NOSIGNAL);

        if(n <= 0)
            return false;

        p += n;
        size -= n;
    }

    return true;
}

static void *orbis_server(void *arg)
{
    (void)arg;

    int server = socket(AF_INET, SOCK_STREAM, 0);

    if(server < 0)
        return NULL;

    int opt = 1;

    setsockopt(server, SOL_SOCKET,
        SO_REUSEADDR, &opt, sizeof(opt));

    struct sockaddr_in addr;

    memset(&addr, 0, sizeof(addr));

    addr.sin_family = AF_INET;
    addr.sin_port = htons(ORBIS_PORT);
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);

    if(bind(server, (struct sockaddr *)&addr,
        sizeof(addr)) < 0)
    {
        close(server);
        return NULL;
    }

    if(listen(server, 8) < 0)
    {
        close(server);
        return NULL;
    }

    uint8_t *copy = malloc(ORBIS_MAX);

    if(!copy)
    {
        close(server);
        return NULL;
    }

    while(1)
    {
        int client = accept(server, NULL, NULL);

        if(client < 0)
            continue;

        struct timeval timeout = {2, 0};

        setsockopt(client, SOL_SOCKET,
            SO_RCVTIMEO, &timeout, sizeof(timeout));

        setsockopt(client, SOL_SOCKET,
            SO_SNDTIMEO, &timeout, sizeof(timeout));

        char req[2048];

        ssize_t count = recv(
            client, req, sizeof(req)-1, 0);

        if(count <= 0)
        {
            close(client);
            continue;
        }

        req[count] = 0;

        char header[512];

        if(strncmp(req, "GET /frame ", 11) == 0)
        {
            pthread_mutex_lock(&orbis_lock);

            size_t size = orbis_size;
            uint64_t seq = orbis_seq;

            memcpy(copy, orbis_frame, size);

            pthread_mutex_unlock(&orbis_lock);

            snprintf(header, sizeof(header),
                "HTTP/1.1 200 OK\r\n"
                "Content-Type: application/octet-stream\r\n"
                "Content-Length: %zu\r\n"
                "X-Frame: %llu\r\n"
                "Cache-Control: no-store\r\n"
                "Connection: close\r\n\r\n",
                size, (unsigned long long)seq);

            if(orbis_send(client, header, strlen(header)))
                orbis_send(client, copy, size);
        }
        else
        {
            snprintf(header, sizeof(header),
                "HTTP/1.1 200 OK\r\n"
                "Content-Type: text/html; charset=utf-8\r\n"
                "Content-Length: %zu\r\n"
                "Cache-Control: no-store\r\n"
                "Connection: close\r\n\r\n",
                strlen(orbis_html));

            if(orbis_send(client, header, strlen(header)))
                orbis_send(client, orbis_html,
                    strlen(orbis_html));
        }

        close(client);
    }

    return NULL;
}

static void orbis_start_server(void)
{
    pthread_t thread;

    if(pthread_create(
        &thread, NULL, orbis_server, NULL) == 0)
    {
        pthread_detach(thread);
    }
}

static inline void orbis_stream_push(
    const uint8_t *data, size_t size)
{
    if(!data || !size)
        return;

    pthread_once(&orbis_once, orbis_start_server);

    if(size > ORBIS_MAX)
        return;

    if(pthread_mutex_trylock(&orbis_lock) != 0)
        return;

    memcpy(orbis_frame, data, size);

    orbis_size = size;
    orbis_seq++;

    pthread_mutex_unlock(&orbis_lock);
}

#endif
