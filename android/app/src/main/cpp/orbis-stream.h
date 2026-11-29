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

#define ORBIS_PORT 8090
#define ORBIS_QUEUE 600
#define ORBIS_MAX (2 * 1024 * 1024)
#define ORBIS_PARAM 8192
#define ORBIS_MEMORY (32 * 1024 * 1024)

typedef struct {
    uint8_t *data;
    size_t size;
    uint64_t seq;
} OrbisFrame;

static OrbisFrame frames[ORBIS_QUEUE];

static uint8_t sps[ORBIS_PARAM];
static uint8_t pps[ORBIS_PARAM];

static size_t sps_size = 0;
static size_t pps_size = 0;
static size_t memory_used = 0;

static uint64_t sequence = 0;
static uint64_t oldest = 1;
static uint64_t last_idr = 0;

static pthread_mutex_t orbis_lock =
    PTHREAD_MUTEX_INITIALIZER;

static pthread_once_t orbis_once =
    PTHREAD_ONCE_INIT;

static size_t find_start(
    const uint8_t *b, size_t n,
    size_t from, size_t *prefix)
{
    for(size_t i = from; i + 2 < n; i++)
    {
        if(b[i] == 0 && b[i+1] == 0)
        {
            if(b[i+2] == 1)
            {
                *prefix = 3;
                return i;
            }

            if(i + 3 < n &&
                b[i+2] == 0 && b[i+3] == 1)
            {
                *prefix = 4;
                return i;
            }
        }
    }

    return n;
}

static bool inspect_video(
    const uint8_t *data, size_t size)
{
    bool key = false;

    size_t prefix = 0;

    size_t pos = find_start(
        data, size, 0, &prefix);

    while(pos < size &&
          pos + prefix < size)
    {
        size_t start = pos + prefix;
        size_t next_prefix = 0;

        size_t end = find_start(
            data, size, start + 1,
            &next_prefix);

        uint8_t type = data[start] & 31;
        size_t length = end - start;

        if(type == 7 && length <= ORBIS_PARAM)
        {
            memcpy(sps, data + start, length);
            sps_size = length;
        }

        if(type == 8 && length <= ORBIS_PARAM)
        {
            memcpy(pps, data + start, length);
            pps_size = length;
        }

        if(type == 5)
            key = true;

        pos = end;
        prefix = next_prefix;
    }

    return key;
}

static const char orbis_html[] =
"<!DOCTYPE html>"
"<html><head>"
"<meta name='viewport' content='width=device-width,initial-scale=1'>"
"<title>OrbisView</title>"
"<style>"
"body{background:#101014;color:white;"
"font-family:Arial;text-align:center;margin:12px}"
"h1{color:#a970ff}"
"canvas{width:100%;background:black;aspect-ratio:16/9}"
"button{background:#9147ff;color:white;border:0;"
"padding:15px 25px;border-radius:12px;font-size:16px}"
"#info{font-size:13px;color:#aaa}"
"</style></head><body>"
"<h1>ORBISVIEW</h1>"
"<canvas id='screen'></canvas>"
"<p id='msg'>Pronto para iniciar</p>"
"<button id='play'>Assistir gameplay</button>"
"<p id='info'></p>"
"<p>Experimental V0.4.2</p>"
"<script>"
"const msg=document.getElementById('msg');"
"const info=document.getElementById('info');"
"const canvas=document.getElementById('screen');"
"const ctx=canvas.getContext('2d');"
"let decoder=null,running=false,ready=false;"
"let sps=null,pps=null,last=0,ts=0;"
"let total=0,rendered=0;"

"window.onerror=m=>{msg.textContent='Erro JS: '+m;};"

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

"function saveParams(n){"
"for(let u of n){"
"if(u.type===7)sps=u.data;"
"if(u.type===8)pps=u.data;}}"

"async function config(){"
"let r=await fetch('/config',{cache:'no-store'});"
"if(r.ok){"
"saveParams(units(new Uint8Array(await r.arrayBuffer())));"
"}}"

"function hex(n){"
"return n.toString(16).padStart(2,'0');}"

"async function process(b){"
"let n=units(b);total++;saveParams(n);"
"let key=n.some(u=>u.type===5);"
"if(!sps||!pps){"
"if(total%30===1||key)await config();}"
"info.textContent='Amostras: '+total+"
"' | Imagens: '+rendered+"
"' | SPS: '+!!sps+' | PPS: '+!!pps+"
"' | IDR: '+key;"
"if(!ready){"
"if(!sps||!pps||!key||sps.length<4){"
"msg.textContent='Aguardando SPS/PPS e IDR';return;}"
"decoder.configure({"
"codec:'avc1.'+hex(sps[1])+hex(sps[2])+hex(sps[3]),"
"optimizeForLatency:true});"
"ready=true;"
"msg.textContent='Decodificando video';}"
"if(!n.some(u=>u.type===1||u.type===5))return;"
"if(key&&sps&&pps){"
"let out=new Uint8Array(8+sps.length+pps.length+b.length);"
"out.set([0,0,0,1],0);out.set(sps,4);"
"out.set([0,0,0,1],4+sps.length);"
"out.set(pps,8+sps.length);"
"out.set(b,8+sps.length+pps.length);b=out;}"
"decoder.decode(new EncodedVideoChunk({"
"type:key?'key':'delta',"
"timestamp:ts+=16667,data:b}));"
"}"

"async function start(){"
"if(running)return;"
"msg.textContent='Iniciando...';"
"if(!window.VideoDecoder){"
"msg.textContent='WebCodecs indisponivel';return;}"
"running=true;ready=false;last=0;"
"total=0;rendered=0;ts=0;"
"if(decoder&&decoder.state!=='closed')decoder.close();"
"decoder=new VideoDecoder({"
"output:f=>{"
"if(canvas.width!==f.displayWidth)"
"canvas.width=f.displayWidth;"
"if(canvas.height!==f.displayHeight)"
"canvas.height=f.displayHeight;"
"ctx.drawImage(f,0,0);f.close();rendered++;"
"msg.textContent='TRANSMITINDO';},"
"error:e=>{running=false;ready=false;"
"msg.textContent='Erro decoder: '+e.message;}"
"});"
"try{"
"await config();"
"while(running){"
"if(decoder.decodeQueueSize>12){"
"await new Promise(r=>setTimeout(r,5));continue;}"
"let r=await fetch('/frame?after='+last,"
"{cache:'no-store'});"
"if(r.status===204){"
"await new Promise(r=>setTimeout(r,10));continue;}"
"if(!r.ok)throw Error('HTTP '+r.status);"
"let seq=Number(r.headers.get('X-Frame'));"
"let b=new Uint8Array(await r.arrayBuffer());"
"if(last&&seq!==last+1){"
"if(decoder.state==='configured')decoder.reset();"
"ready=false;}"
"last=seq;"
"if(decoder.state==='closed')break;"
"await process(b);"
"}}catch(e){"
"msg.textContent='Erro: '+e.message;"
"running=false;}"
"}"
"document.getElementById('play')."
"addEventListener('click',start);"
"</script></body></html>";

static bool orbis_send(
    int fd, const void *data, size_t size)
{
    const uint8_t *p = data;

    while(size > 0)
    {
        ssize_t n = send(
            fd, p, size, MSG_NOSIGNAL);

        if(n <= 0)
            return false;

        p += n;
        size -= n;
    }

    return true;
}

static void send_response(
    int fd, const char *type,
    const void *data, size_t size,
    uint64_t seq)
{
    char header[512];

    snprintf(header, sizeof(header),
        "HTTP/1.1 200 OK\r\n"
        "Content-Type: %s\r\n"
        "Content-Length: %zu\r\n"
        "X-Frame: %llu\r\n"
        "Cache-Control: no-store\r\n"
        "Connection: close\r\n\r\n",
        type, size,
        (unsigned long long)seq);

    if(orbis_send(fd, header, strlen(header)))
        orbis_send(fd, data, size);
}

static void *orbis_server(void *arg)
{
    (void)arg;

    int server = socket(
        AF_INET, SOCK_STREAM, 0);

    if(server < 0)
        return NULL;

    int opt = 1;

    setsockopt(server, SOL_SOCKET,
        SO_REUSEADDR, &opt, sizeof(opt));

    struct sockaddr_in addr;

    memset(&addr, 0, sizeof(addr));

    addr.sin_family = AF_INET;
    addr.sin_port = htons(ORBIS_PORT);
    addr.sin_addr.s_addr =
        htonl(INADDR_LOOPBACK);

    if(bind(server,
        (struct sockaddr *)&addr,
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
        int client = accept(
            server, NULL, NULL);

        if(client < 0)
            continue;

        struct timeval timeout = {2, 0};

        setsockopt(client, SOL_SOCKET,
            SO_RCVTIMEO,
            &timeout, sizeof(timeout));

        setsockopt(client, SOL_SOCKET,
            SO_SNDTIMEO,
            &timeout, sizeof(timeout));

        char req[2048];

        ssize_t count = recv(
            client, req, sizeof(req)-1, 0);

        if(count <= 0)
        {
            close(client);
            continue;
        }

        req[count] = 0;

        if(strncmp(req, "GET /config ", 12) == 0)
        {
            size_t size = 0;

            const uint8_t prefix[] = {0,0,0,1};

            pthread_mutex_lock(&orbis_lock);

            if(sps_size)
            {
                memcpy(copy + size, prefix, 4);
                size += 4;

                memcpy(copy + size, sps, sps_size);
                size += sps_size;
            }

            if(pps_size)
            {
                memcpy(copy + size, prefix, 4);
                size += 4;

                memcpy(copy + size, pps, pps_size);
                size += pps_size;
            }

            pthread_mutex_unlock(&orbis_lock);

            send_response(client,
                "application/octet-stream",
                copy, size, 0);
        }
        else if(strncmp(req,
            "GET /frame?after=", 17) == 0)
        {
            uint64_t after =
                strtoull(req + 17, NULL, 10);

            size_t size = 0;
            uint64_t seq = 0;

            pthread_mutex_lock(&orbis_lock);

            if(after < sequence)
            {
                seq = after + 1;

                if(after == 0 &&
                    last_idr >= oldest)
                {
                    seq = last_idr;
                }

                if(seq < oldest)
                {
                    seq = last_idr >= oldest
                        ? last_idr : oldest;
                }

                OrbisFrame *f =
                    &frames[seq % ORBIS_QUEUE];

                if(f->seq == seq && f->data)
                {
                    size = f->size;
                    memcpy(copy, f->data, size);
                }
            }

            pthread_mutex_unlock(&orbis_lock);

            if(!size)
            {
                const char *empty =
                    "HTTP/1.1 204 No Content\r\n"
                    "Cache-Control: no-store\r\n"
                    "Connection: close\r\n\r\n";

                orbis_send(client,
                    empty, strlen(empty));
            }
            else
            {
                send_response(client,
                    "application/octet-stream",
                    copy, size, seq);
            }
        }
        else
        {
            send_response(client,
                "text/html; charset=utf-8",
                orbis_html,
                strlen(orbis_html), 0);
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
    if(!data || !size || size > ORBIS_MAX)
        return;

    pthread_once(
        &orbis_once, orbis_start_server);

    uint8_t *copy = malloc(size);

    if(!copy)
        return;

    memcpy(copy, data, size);

    pthread_mutex_lock(&orbis_lock);

    bool key = inspect_video(data, size);

    uint64_t seq = ++sequence;

    while(oldest < seq &&
        (seq - oldest >= ORBIS_QUEUE ||
        memory_used + size > ORBIS_MEMORY))
    {
        OrbisFrame *old =
            &frames[oldest % ORBIS_QUEUE];

        if(old->data)
        {
            memory_used -= old->size;
            free(old->data);
            old->data = NULL;
            old->size = 0;
        }

        oldest++;
    }

    OrbisFrame *f =
        &frames[seq % ORBIS_QUEUE];

    f->data = copy;
    f->size = size;
    f->seq = seq;

    memory_used += size;

    if(key)
        last_idr = seq;

    pthread_mutex_unlock(&orbis_lock);
}

#endif
