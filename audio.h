#pragma once
#include <SDL.h>
#include <pulse/pulseaudio.h>
#include <sndfile.h>
#include <mpg123.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <deque>
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <vector>

namespace light {
#ifdef LIGHT_NEON
constexpr auto title="Neon VR",configDir="neonvr",panelTitle="Neon";
#else
constexpr auto title="Virtual Light Machine VR",configDir="vlmvr",panelTitle="Virtual Light Machine";
#endif
namespace fs=std::filesystem;
using Block=std::array<int16_t,1470>;
constexpr double pi=3.141592653589793;
inline std::string suffix(fs::path p){
    auto ext=p.extension().string();
    for(char& c:ext)c=char(std::tolower((unsigned char)c));
    return ext;
}
inline std::vector<fs::path> library(fs::path path){
    std::vector<fs::path> list;
    std::error_code ec;
    if(fs::is_regular_file(path,ec))list.push_back(path);
    else for(fs::recursive_directory_iterator i(path,fs::directory_options::skip_permission_denied,ec),end;
             !ec && i!=end && list.size()<4096;i.increment(ec)){
        if(!i->is_regular_file(ec))continue;
        auto ext=suffix(i->path());
        if(ext==".mp3" || ext==".wav" || ext==".flac" || ext==".ogg")list.push_back(i->path());
    }
    std::sort(list.begin(),list.end());return list;
}

// Original eight-bar stereo pattern. All oscillators use the sample clock.
struct Music {
    uint64_t sample=0;
    uint32_t rng=1947;
    float noise=0;
    void render(Block& pcm){
        constexpr int roots[]={38,38,34,34,41,41,36,36};
        constexpr int steps[]={0,7,12,19,15,12,7,10,0,12,19,22,24,15,10,7};
        auto freq=[](int n){return 440.*std::exp2((n-69)/12.);};
        for(int i=0;i<735;i++,sample++){
            int bar=(sample/88200)%8,root=roots[bar];
            double beat=(sample%22050)/44100.,pos=(sample%88200)/44100.;
            int step=(sample/11025)%8;
            double t=beat>=.25?beat-.25:beat;
            double kick=.38*sin(2*pi*(50*beat+1.6*(1-exp(-35*beat))))*exp(-13*beat);
            rng=rng*1664525u+1013904223u;
            float n=float(rng>>8)/8388608.f-1;
            double hat=(n-noise)*(.045*exp(-85*t)+((step%4==2)?.085*exp(-23*beat):0.));
            noise=n;
            double bass=.19*sin(2*pi*freq(root)*beat)*sin(pi*std::min(1.,beat*2))*exp(-2*beat);
            double bell=2*pi*freq(root+24+steps[(sample/11025)%16])*t;
            double pluck=(sin(bell+.35*sin(2*bell))+ .22*sin(bell*3))*exp(-14*t)
                          *std::min(1.,t*240)*std::min(1.,(.25-t)*80);
            for(int ear=0;ear<2;ear++){
                double pad=(sin(2*pi*freq(root+12)*pos)+sin(2*pi*(freq(root+19)+ear*.28)*pos)
                        +sin(2*pi*freq(root+15)*pos))*.055*sin(pos*pi*.5);
                double v=kick+hat+bass+pad+pluck*((step%2==ear)?.155:.065);
                pcm[2*i+ear]=int16_t(std::clamp(v,-1.,1.)*26214);
            }
        }
    }
};

// Decode incrementally. SDL converts the native rate and channel count before
// the block goes to both the player and the light machine.
struct Track {
    SNDFILE* file=nullptr;
    mpg123_handle* mp3=nullptr;
    SDL_AudioStream* convert=nullptr;
    bool done=false;
    int channels=0;
    long rate=0;
    int64_t decoded=0,returned=0;
    void close(){
        if(file)sf_close(file);
        if(mp3)mpg123_delete(mp3);
        if(convert)SDL_FreeAudioStream(convert);
        file=nullptr;mp3=nullptr;convert=nullptr;done=false;
    }
    ~Track(){close();}
    bool open(const fs::path& path){
        close();
        channels=0;rate=0;decoded=returned=0;
        if(suffix(path)==".mp3"){
            int encoding=0;
            mp3=mpg123_new(nullptr,nullptr);
            if(!mp3 || mpg123_open(mp3,path.c_str())!=MPG123_OK ||
               mpg123_getformat(mp3,&rate,&channels,&encoding)!=MPG123_OK || encoding!=MPG123_ENC_SIGNED_16)return false;
            mpg123_format_none(mp3);
            mpg123_format(mp3,rate,channels,encoding);
        }else{
            SF_INFO spec{};
            file=sf_open(path.c_str(),SFM_READ,&spec);
            if(!file)return false;
            channels=spec.channels;rate=spec.samplerate;
        }
        if(rate<8000 || rate>384000 || channels<1 || channels>8)return false;
        convert=SDL_NewAudioStream(AUDIO_S16SYS,channels,int(rate),AUDIO_S16SYS,2,44100);
        return convert;
    }
    int read(int16_t* output,int pairs){
        if(!convert)return 0;
        while(!done && SDL_AudioStreamAvailable(convert)<pairs*4){
            int16_t samples[8192];
            size_t bytes=0;
            if(file)bytes=sf_readf_short(file,samples,8192/channels)*channels*sizeof(int16_t);
            else{
                auto result=mpg123_read(mp3,reinterpret_cast<unsigned char*>(samples),sizeof samples,&bytes);
                if(result!=MPG123_OK)done=true;
            }
            if(!bytes || SDL_AudioStreamPut(convert,samples,int(bytes))<0)done=true;
            decoded+=bytes/(2*channels);
            if(done){
                // SDL2 can retain the resampler tail after Flush. Supply a guard
                // block, then trim to the duration of actual decoded frames.
                if(rate!=44100){
                    std::fill_n(samples,8192,0);
                    SDL_AudioStreamPut(convert,samples,8192/channels*channels*2);
                }
                SDL_AudioStreamFlush(convert);
            }
        }
        if(done)pairs=int(std::clamp<int64_t>((decoded*44100+rate/2)/rate-returned,0,pairs));
        int got=pairs?std::max(0,SDL_AudioStreamGet(convert,output,pairs*4))/4:0;
        returned+=got;
        return got;
    }
};

// Explicit playback monitor only. No default capture fallback, no playback of
// incoming sound, no audio recorded to disk. Callbacks run on the worker.
struct Monitor {
    pa_mainloop* loop=nullptr;
    pa_context* ctx=nullptr;
    pa_stream* stream=nullptr;
    std::string name;
    std::deque<int16_t> ring;
    bool failed=false;
    int retry=0,recheck=0;
    std::string output;
    uint64_t pairs=0;
    void close(){
        if(stream){pa_stream_disconnect(stream);pa_stream_unref(stream);stream=nullptr;}
        if(ctx){pa_context_disconnect(ctx);pa_context_unref(ctx);ctx=nullptr;}
        if(loop){pa_mainloop_free(loop);loop=nullptr;}
        name.clear();output.clear();ring.clear();failed=false;recheck=0;
    }
    ~Monitor(){close();}
    static void read(pa_stream* s,size_t,void* user){
        auto& self=*static_cast<Monitor*>(user);
        const void* data=nullptr;size_t bytes=0;
        if(pa_stream_peek(s,&data,&bytes)<0){self.failed=true;return;}
        if(!bytes)return;
        auto device=pa_stream_get_device_name(s);
        if(!device || self.name!=device)self.failed=true;
        else if(data){
            auto p=static_cast<const int16_t*>(data);
            self.ring.insert(self.ring.end(),p,p+bytes/2);
            self.pairs+=bytes/4;
            while(self.ring.size()>1470*4)self.ring.pop_front();
        }
        pa_stream_drop(s);
    }
    static void sink(pa_context* c,const pa_sink_info* info,int end,void* user){
        auto& self=*static_cast<Monitor*>(user);
        if(end){if(!self.stream)self.failed=true;return;}
        if(!info || !info->monitor_source_name || !*info->monitor_source_name){self.failed=true;return;}
        self.name=info->monitor_source_name;
        pa_sample_spec spec{PA_SAMPLE_S16NE,44100,2};
        self.stream=pa_stream_new(c,"Playback Monitor",&spec,nullptr);
        if(!self.stream){self.failed=true;return;}
        pa_stream_set_read_callback(self.stream,read,user);
        pa_buffer_attr attr{44100u*4/5,UINT32_MAX,UINT32_MAX,UINT32_MAX,882u*4};
        if(pa_stream_connect_record(self.stream,self.name.c_str(),&attr,
              pa_stream_flags_t(PA_STREAM_ADJUST_LATENCY|PA_STREAM_DONT_MOVE))<0)self.failed=true;
        std::cerr<<"[vlm] monitor "<<self.name<<"\n";
    }
    static void server(pa_context* c,const pa_server_info* info,void* user){
        auto& self=*static_cast<Monitor*>(user);
        if(!info || !info->default_sink_name){self.failed=true;return;}
        if(!self.output.empty()){
            if(self.output!=info->default_sink_name){self.failed=true;self.retry=-1;}
            return;
        }
        self.output=info->default_sink_name;
        auto op=pa_context_get_sink_info_by_name(c,info->default_sink_name,sink,user);
        if(op)pa_operation_unref(op);else static_cast<Monitor*>(user)->failed=true;
    }
    static void state(pa_context* c,void* user){
        if(pa_context_get_state(c)!=PA_CONTEXT_READY)return;
        auto op=pa_context_get_server_info(c,server,user);
        if(op)pa_operation_unref(op);else static_cast<Monitor*>(user)->failed=true;
    }
    bool poll(Block& out){
        out.fill(0);
        if(failed){close();retry=retry<0?0:120;}
        if(retry>0){--retry;return false;}
        if(!loop){
            loop=pa_mainloop_new();
            if(loop)ctx=pa_context_new(pa_mainloop_get_api(loop),title);
            if(!ctx){failed=true;return false;}
            pa_context_set_state_callback(ctx,state,this);
            if(pa_context_connect(ctx,nullptr,PA_CONTEXT_NOAUTOSPAWN,nullptr)<0)failed=true;
        }
        for(int i=0;i<16 && !failed;i++){
            int result=pa_mainloop_iterate(loop,0,nullptr);
            if(result<0)failed=true;
            if(result<=0)break;
        }
        if(!PA_CONTEXT_IS_GOOD(pa_context_get_state(ctx)) ||
            (stream && !PA_STREAM_IS_GOOD(pa_stream_get_state(stream))))failed=true;
        if(failed || !stream || pa_stream_get_state(stream)!=PA_STREAM_READY)return false;
        if(++recheck>=120){recheck=0;state(ctx,this);}
        if(ring.size()>=out.size()){
            std::copy_n(ring.begin(),out.size(),out.begin());
            ring.erase(ring.begin(),ring.begin()+out.size());
        }
        return true;
    }
};
}
