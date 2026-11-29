#ifndef ORBIS_STREAM_H
#define ORBIS_STREAM_H

#include "orbis-audio.h"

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
#include <netinet/tcp.h>

#define ORBIS_PORT 8090
#define ORBIS_QUEUE 600
#define ORBIS_MAX (2 * 1024 * 1024)
#define ORBIS_MEMORY (32 * 1024 * 1024)
#define ORBIS_PARAM 8192

#define AUDIO_QUEUE 128
#define AUDIO_MAX 65536

typedef struct {
    uint8_t *data;
    size_t size;
    uint64_t seq;
    bool key;
} OrbisFrame;

typedef struct {
    uint8_t data[AUDIO_MAX];
    size_t size;
    uint32_t rate;
    uint32_t channels;
    uint64_t seq;
} OrbisAudio;

static OrbisFrame frames[ORBIS_QUEUE];
static OrbisAudio audio_frames[AUDIO_QUEUE];

static uint64_t audio_sequence = 0;

static pthread_mutex_t audio_lock =
    PTHREAD_MUTEX_INITIALIZER;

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

void orbis_audio_push(
    const int16_t *samples,
    size_t sample_count,
    uint32_t sample_rate,
    uint32_t channels)
{
    if(!samples || !sample_count ||
       sample_count > AUDIO_MAX / sizeof(int16_t) ||
       !sample_rate || !channels ||
       channels > 8 ||
       sample_count % channels)
        return;

    size_t size = sample_count * sizeof(int16_t);

    pthread_mutex_lock(&audio_lock);

    uint64_t seq = ++audio_sequence;

    OrbisAudio *a =
        &audio_frames[seq % AUDIO_QUEUE];

    memcpy(a->data, samples, size);

    a->size = size;
    a->rate = sample_rate;
    a->channels = channels;
    a->seq = seq;

    pthread_mutex_unlock(&audio_lock);
}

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

    size_t pos =
        find_start(data,size,0,&prefix);

    while(pos < size &&
          pos + prefix < size)
    {
        size_t start = pos + prefix;
        size_t next_prefix = 0;

        size_t end = find_start(
            data,size,start+1,&next_prefix);

        uint8_t type = data[start] & 31;
        size_t length = end - start;

        if(type == 7 && length <= ORBIS_PARAM)
        {
            memcpy(sps,data+start,length);
            sps_size = length;
        }

        if(type == 8 && length <= ORBIS_PARAM)
        {
            memcpy(pps,data+start,length);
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
"<title>ONSTREAM</title>"
"<style>"
"body{background:#0b0b0d;color:white;"
"font-family:Arial;text-align:center;margin:12px}"
"h1{font-style:italic;letter-spacing:1px}"
"h1 span{color:#ed2338}"
"canvas{width:100%;max-width:1280px;"
"background:black;aspect-ratio:16/9;"
"border-radius:8px}"
"button{background:#c51d30;color:white;"
"border:0;padding:14px 20px;"
"border-radius:10px;font-size:15px;margin:4px}"
"#info,#audioinfo{font-size:13px;color:#aaa}"
"</style></head><body>"
"<h1>ON<span>STREAM</span></h1>"
"<canvas id='screen'></canvas>"
"<p id='msg'>Pronto para transmitir</p>"
"<button id='play'>Assistir gameplay</button>"
"<button id='sound'>Ativar audio</button>"
"<button id='full'>Tela cheia</button>"
"<p id='info'></p>"
"<p id='audioinfo'>Audio desativado</p>"
"<p>V0.6 - Audio Update</p>"
"<script>"

"const msg=document.getElementById('msg');"
"const info=document.getElementById('info');"
"const ai=document.getElementById('audioinfo');"
"const canvas=document.getElementById('screen');"
"const ctx=canvas.getContext('2d');"

"let decoder=null,running=false,ready=false;"
"let sps=null,pps=null,ts=0;"
"let rendered=0,fps=0,keys=0;"
"let pending=new Uint8Array(0);"

"let ac=null,audioRunning=false;"
"let audioNext=0,audioPackets=0;"
"let audioAbort=null,audioGain=null;"
"let audioGeneration=0;"

"setInterval(()=>{"
"info.textContent='FPS: '+fps+"
"' | Imagens: '+rendered+"
"' | Keyframes: '+keys+"
"' | Fila: '+(decoder&&decoder.state!=='closed'"
"?decoder.decodeQueueSize:0)+"
"' | SPS: '+!!sps+' | PPS: '+!!pps;"
"fps=0;"
"if(audioRunning&&audioPackets>0)"
"ai.textContent='AUDIO ATIVO | Pacotes: '+audioPackets;"
"},1000);"

"function units(b){"
"let a=[];"
"for(let i=0;i+2<b.length;i++){"
"if(b[i]===0&&b[i+1]===0){"
"if(b[i+2]===1){a.push([i,i+3]);i+=2;}"
"else if(i+3<b.length&&"
"b[i+2]===0&&b[i+3]===1){"
"a.push([i,i+4]);i+=3;}}}"
"return a.filter(v=>v[1]<b.length)"
".map((v,i)=>({"
"type:b[v[1]]&31,"
"data:b.slice(v[1],i+1<a.length?a[i+1][0]:b.length)"
"}));}"

"function hex(n){"
"return n.toString(16).padStart(2,'0');}"

"function makeDecoder(){"
"return new VideoDecoder({"
"output:f=>{"
"try{"
"if(canvas.width!==f.displayWidth)"
"canvas.width=f.displayWidth;"
"if(canvas.height!==f.displayHeight)"
"canvas.height=f.displayHeight;"
"ctx.drawImage(f,0,0);"
"rendered++;fps++;"
"msg.textContent='TRANSMITINDO';"
"}finally{f.close();}},"
"error:e=>{ready=false;"
"msg.textContent='Ressincronizando: '+e.message;}"
"});}"

"async function process(b,reset){"
"if(reset){"
"if(decoder&&decoder.state==='configured')"
"decoder.reset();"
"ready=false;}"

"let n=units(b);"

"for(let u of n){"
"if(u.type===7)sps=u.data;"
"if(u.type===8)pps=u.data;}"

"let key=n.some(u=>u.type===5);"
"let picture=n.some(u=>u.type===1||u.type===5);"

"if(!picture)return;"
"if(key)keys++;"

"if(!decoder||decoder.state==='closed'){"
"decoder=makeDecoder();ready=false;}"

"if(!ready){"
"if(!sps||!pps||!key||sps.length<4){"
"msg.textContent='Aguardando quadro-chave';return;}"

"decoder.configure({"
"codec:'avc1.'+hex(sps[1])+hex(sps[2])+hex(sps[3]),"
"optimizeForLatency:true,"
"hardwareAcceleration:'prefer-hardware'});"
"ready=true;}"

"if(key&&sps&&pps){"
"let out=new Uint8Array(8+sps.length+pps.length+b.length);"
"out.set([0,0,0,1],0);"
"out.set(sps,4);"
"out.set([0,0,0,1],4+sps.length);"
"out.set(pps,8+sps.length);"
"out.set(b,8+sps.length+pps.length);"
"b=out;}"

"while(decoder.state==='configured'&&"
"decoder.decodeQueueSize>8&&running){"
"await new Promise(r=>setTimeout(r,4));}"

"if(!running||decoder.state!=='configured')return;"

"try{"
"decoder.decode(new EncodedVideoChunk({"
"type:key?'key':'delta',"
"timestamp:ts+=16667,data:b}));"
"}catch(e){"
"ready=false;"
"if(decoder.state==='configured')decoder.reset();"
"msg.textContent='Aguardando novo keyframe: '+e.message;"
"}}"

"async function start(){"
"if(running)return;"
"if(!window.VideoDecoder){"
"msg.textContent='WebCodecs indisponivel';return;}"

"running=true;ready=false;"
"rendered=0;ts=0;keys=0;"
"sps=null;pps=null;"
"pending=new Uint8Array(0);"

"if(decoder&&decoder.state!=='closed')decoder.close();"
"decoder=makeDecoder();"

"let reader=null;"

"try{"
"msg.textContent='Conectando ao servidor...';"
"let response=await fetch('/live',{cache:'no-store'});"
"if(!response.ok)throw Error('HTTP '+response.status);"
"reader=response.body.getReader();"

"while(running){"
"let result=await reader.read();"
"if(result.done)break;"

"let combined=new Uint8Array("
"pending.length+result.value.length);"
"combined.set(pending);"
"combined.set(result.value,pending.length);"
"pending=combined;"

"let offset=0;"

"while(pending.length-offset>=8&&running){"
"let view=new DataView(pending.buffer,offset,8);"
"let size=view.getUint32(0);"
"let flags=view.getUint32(4);"

"if(size>2200000)throw Error('Pacote invalido');"
"if(pending.length-offset<8+size)break;"

"let b=pending.slice(offset+8,offset+8+size);"
"await process(b,(flags&1)!==0);"
"offset+=8+size;}"

"pending=pending.slice(offset);"
"}"

"if(running)msg.textContent='Conexao encerrada';"
"}catch(e){msg.textContent='Erro: '+e.message;}"
"finally{"
"running=false;ready=false;"
"if(reader)try{await reader.cancel();}catch(e){}"
"if(decoder&&decoder.state!=='closed')decoder.close();"
"}}"

"function playPCM(b,rate,channels){"
"if(!ac||ac.state!=='running')return;"
"if(rate<8000||rate>192000||"
"channels<1||channels>8)return;"

"let count=Math.floor(b.length/(2*channels));"
"if(!count)return;"

"let now=ac.currentTime;"

"if(audioNext<now)"
"audioNext=now+0.10;"

"if(audioNext>now+0.35)return;"

"let buffer=ac.createBuffer(channels,count,rate);"
"let view=new DataView(b.buffer,b.byteOffset,b.byteLength);"

"for(let c=0;c<channels;c++){"
"let out=buffer.getChannelData(c);"
"for(let i=0;i<count;i++){"
"out[i]=view.getInt16((i*channels+c)*2,true)/32768;"
"}}"

"let source=ac.createBufferSource();"
"source.buffer=buffer;"
"source.connect(audioGain);"
"source.onended=()=>source.disconnect();"
"source.start(audioNext);"
"audioNext+=buffer.duration;"
"audioPackets++;"
"}"

"async function startAudio(){"
"if(audioRunning)return;"

"let generation=++audioGeneration;"
"let reader=null;"

"audioRunning=true;"
"audioPackets=0;"
"audioNext=0;"
"audioAbort=new AbortController();"

"try{"
"let AudioClass=window.AudioContext||window.webkitAudioContext;"
"if(!AudioClass)throw Error('AudioContext indisponivel');"

"if(!ac||ac.state==='closed'){"
"ac=new AudioClass();"
"audioGain=ac.createGain();"
"audioGain.connect(ac.destination);"
"}"

"audioGain.gain.value=1;"
"await ac.resume();"

"if(generation!==audioGeneration)return;"

"ai.textContent='Aguardando audio do PS4...';"
"document.getElementById('sound').textContent='Desativar audio';"

"let response=await fetch('/audio',{"
"cache:'no-store',signal:audioAbort.signal});"

"if(!response.ok)throw Error('HTTP '+response.status);"

"reader=response.body.getReader();"
"let p=new Uint8Array(0);"

"while(audioRunning&&generation===audioGeneration){"
"let result=await reader.read();"
"if(result.done)break;"

"let combined=new Uint8Array(p.length+result.value.length);"
"combined.set(p);"
"combined.set(result.value,p.length);"
"p=combined;"

"let offset=0;"

"while(p.length-offset>=12&&audioRunning&&"
"generation===audioGeneration){"

"let v=new DataView(p.buffer,offset,12);"
"let size=v.getUint32(0);"
"let rate=v.getUint32(4);"
"let channels=v.getUint32(8);"

"if(size>65536)throw Error('Audio invalido');"
"if(p.length-offset<12+size)break;"

"playPCM(p.slice(offset+12,offset+12+size),rate,channels);"
"offset+=12+size;"
"}"

"p=p.slice(offset);"
"}"

"if(generation===audioGeneration)"
"ai.textContent='Conexao de audio encerrada';"

"}catch(e){"
"if(generation===audioGeneration&&e.name!=='AbortError')"
"ai.textContent='Erro audio: '+e.message;"
"}finally{"
"if(reader)try{await reader.cancel();}catch(e){}"
"if(generation===audioGeneration){"
"audioRunning=false;"
"document.getElementById('sound').textContent='Ativar audio';"
"}}}"

"function stopAudio(){"
"audioRunning=false;"
"audioGeneration++;"
"if(audioAbort)audioAbort.abort();"
"if(audioGain)audioGain.gain.value=0;"
"if(ac){ac.close().catch(()=>{});ac=null;}"
"ai.textContent='Audio desativado';"
"document.getElementById('sound').textContent='Ativar audio';"
"}"

"document.getElementById('play')."
"addEventListener('click',start);"

"document.getElementById('sound')."
"addEventListener('click',()=>{"
"if(audioRunning)stopAudio();else startAudio();"
"});"

"document.getElementById('full')."
"addEventListener('click',()=>{"
"if(canvas.requestFullscreen)"
"canvas.requestFullscreen().catch(()=>{});"
"});"

"</script></body></html>";

static bool orbis_send(
    int fd,const void *data,size_t size)
{
    const uint8_t *p = data;

    while(size > 0)
    {
        ssize_t n =
            send(fd,p,size,MSG_NOSIGNAL);

        if(n <= 0)
            return false;

        p += n;
        size -= n;
    }

    return true;
}

static bool send_stream_header(int client)
{
    const char *header =
        "HTTP/1.1 200 OK\r\n"
        "Content-Type: application/octet-stream\r\n"
        "Cache-Control: no-store\r\n"
        "Connection: close\r\n\r\n";

    return orbis_send(
        client,header,strlen(header));
}

static bool client_closed(int client)
{
    char b;

    ssize_t n = recv(
        client,&b,1,
        MSG_PEEK | MSG_DONTWAIT);

    return n == 0;
}

static void orbis_audio_live(int client)
{
    if(!send_stream_header(client))
        return;

    uint8_t *copy = malloc(AUDIO_MAX);

    if(!copy)
        return;

    pthread_mutex_lock(&audio_lock);

    uint64_t cursor = audio_sequence + 1;

    pthread_mutex_unlock(&audio_lock);

    while(1)
    {
        size_t size = 0;
        uint32_t rate = 0;
        uint32_t channels = 0;

        pthread_mutex_lock(&audio_lock);

        if(audio_sequence >= cursor &&
           audio_sequence - cursor > 16)
        {
            cursor = audio_sequence;
        }

        if(cursor <= audio_sequence)
        {
            OrbisAudio *a =
                &audio_frames[cursor % AUDIO_QUEUE];

            if(a->seq == cursor)
            {
                size = a->size;
                rate = a->rate;
                channels = a->channels;

                memcpy(copy,a->data,size);
            }

            cursor++;
        }

        pthread_mutex_unlock(&audio_lock);

        if(!size)
        {
            if(client_closed(client))
                break;

            usleep(5000);
            continue;
        }

        uint32_t packet[3];

        packet[0] = htonl((uint32_t)size);
        packet[1] = htonl(rate);
        packet[2] = htonl(channels);

        if(!orbis_send(client,packet,sizeof(packet)))
            break;

        if(!orbis_send(client,copy,size))
            break;
    }

    free(copy);
}

static void orbis_live(int client)
{
    if(!send_stream_header(client))
        return;

    uint8_t *copy =
        malloc(ORBIS_MAX + ORBIS_PARAM * 2 + 8);

    if(!copy)
        return;

    uint64_t cursor = 0;
    bool reset = true;

    while(1)
    {
        size_t size = 0;
        uint32_t flags = 0;

        pthread_mutex_lock(&orbis_lock);

        if(cursor < oldest)
        {
            cursor = last_idr >= oldest
                ? last_idr : 0;

            reset = true;
        }

        if(cursor && cursor <= sequence &&
           sequence - cursor > 120 &&
           last_idr > cursor)
        {
            cursor = last_idr;
            reset = true;
        }

        if(cursor && cursor <= sequence)
        {
            OrbisFrame *f =
                &frames[cursor % ORBIS_QUEUE];

            if(f->data && f->seq == cursor)
            {
                if(reset && f->key)
                {
                    const uint8_t prefix[] =
                        {0,0,0,1};

                    if(sps_size)
                    {
                        memcpy(copy+size,prefix,4);
                        size += 4;
                        memcpy(copy+size,sps,sps_size);
                        size += sps_size;
                    }

                    if(pps_size)
                    {
                        memcpy(copy+size,prefix,4);
                        size += 4;
                        memcpy(copy+size,pps,pps_size);
                        size += pps_size;
                    }

                    flags = 1;
                    reset = false;
                }

                memcpy(copy+size,f->data,f->size);
                size += f->size;
                cursor++;
            }
            else
            {
                cursor = 0;
                reset = true;
            }
        }

        pthread_mutex_unlock(&orbis_lock);

        if(!size)
        {
            if(client_closed(client))
                break;

            usleep(5000);
            continue;
        }

        uint32_t packet[2];

        packet[0] = htonl((uint32_t)size);
        packet[1] = htonl(flags);

        if(!orbis_send(client,packet,sizeof(packet)))
            break;

        if(!orbis_send(client,copy,size))
            break;
    }

    free(copy);
}

static void *orbis_client(void *arg)
{
    int client = (int)(intptr_t)arg;

    struct timeval timeout = {3,0};
    int opt = 1;

    setsockopt(client,IPPROTO_TCP,
        TCP_NODELAY,&opt,sizeof(opt));

    setsockopt(client,SOL_SOCKET,
        SO_RCVTIMEO,&timeout,sizeof(timeout));

    setsockopt(client,SOL_SOCKET,
        SO_SNDTIMEO,&timeout,sizeof(timeout));

    char req[2048];

    ssize_t count = recv(
        client,req,sizeof(req)-1,0);

    if(count > 0)
    {
        req[count] = 0;

        if(strncmp(req,"GET /live ",10)==0)
        {
            orbis_live(client);
        }
        else if(strncmp(req,"GET /audio ",11)==0)
        {
            orbis_audio_live(client);
        }
        else
        {
            char header[512];

            snprintf(header,sizeof(header),
                "HTTP/1.1 200 OK\r\n"
                "Content-Type: text/html; charset=utf-8\r\n"
                "Content-Length: %zu\r\n"
                "Cache-Control: no-store\r\n"
                "Connection: close\r\n\r\n",
                strlen(orbis_html));

            if(orbis_send(client,header,strlen(header)))
            {
                orbis_send(
                    client,orbis_html,
                    strlen(orbis_html));
            }
        }
    }

    close(client);
    return NULL;
}

static void *orbis_server(void *arg)
{
    (void)arg;

    int server = socket(
        AF_INET,SOCK_STREAM,0);

    if(server < 0)
        return NULL;

    int opt = 1;

    setsockopt(server,SOL_SOCKET,
        SO_REUSEADDR,&opt,sizeof(opt));

    struct sockaddr_in addr;

    memset(&addr,0,sizeof(addr));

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

    if(listen(server,8)<0)
    {
        close(server);
        return NULL;
    }

    while(1)
    {
        int client = accept(server,NULL,NULL);

        if(client < 0)
            continue;

        pthread_t thread;

        if(pthread_create(
            &thread,NULL,orbis_client,
            (void *)(intptr_t)client)==0)
        {
            pthread_detach(thread);
        }
        else
        {
            close(client);
        }
    }

    return NULL;
}

static void orbis_start_server(void)
{
    pthread_t thread;

    if(pthread_create(
        &thread,NULL,orbis_server,NULL)==0)
    {
        pthread_detach(thread);
    }
}

static inline void orbis_stream_push(
    const uint8_t *data,size_t size)
{
    if(!data||!size||size>ORBIS_MAX)
        return;

    pthread_once(
        &orbis_once,orbis_start_server);

    uint8_t *copy = malloc(size);

    if(!copy)
        return;

    memcpy(copy,data,size);

    pthread_mutex_lock(&orbis_lock);

    bool key = inspect_video(data,size);

    uint64_t seq = ++sequence;

    while(oldest < seq &&
        (seq-oldest >= ORBIS_QUEUE ||
        memory_used+size > ORBIS_MEMORY))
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
    f->key = key;

    memory_used += size;

    if(key)
        last_idr = seq;

    pthread_mutex_unlock(&orbis_lock);
}

#endif

