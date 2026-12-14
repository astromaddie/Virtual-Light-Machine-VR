#pragma once
#include "scene.h"
#include "receiver.h"
#include <condition_variable>
#include <mutex>
#include <thread>

namespace light {
enum Source {Synth,Files,Live,AirPlay};
inline int wrap(int value,int n){return n?(value%n+n)%n:0;}
struct Settings {
    int source=Synth,track=0,preset=0,depth=100,orbit=65,size=100,nearLights=85,sequence=0;
    bool paused=false,panel=false;
    int row=0;
    uint32_t pad=0;
    void change(int delta,int count){
        auto next=[&](int& v,int n){v=wrap(v+delta,n);};
        switch(row){
        case 0:next(source,4);if(!count && source==Files)next(source,4);break;
        case 1:if(source==Files)next(track,count);break;
        case 2:next(preset,int(effects().size()));break;
        case 3:depth=std::clamp(depth+delta*10,0,150);break;
        case 4:orbit=std::clamp(orbit+delta*5,0,100);break;
        case 5:nearLights=std::clamp(nearLights+delta*5,0,100);break;
        case 6:size=std::clamp(size+delta*5,50,200);break;
        case 7:sequence=!sequence;break;
        }
    }
    void navigate(int delta){
        row=wrap(row+delta,8);
        if(row==1 && source!=Files)row+=delta;
    }
    void load(const fs::path& path,int count){
        std::ifstream f(path);Settings a;
        if(f>>a.source>>a.track>>a.preset>>a.depth>>a.orbit>>a.size &&
           a.source>=Synth && a.source<=Live && a.preset>=0 && a.preset<int(effects().size()) &&
           a.depth>=0 && a.depth<=150 && a.orbit>=0 && a.orbit<=100 && a.size>=50 && a.size<=200){
            int near;
            if(f>>near && near>=0 && near<=100)a.nearLights=near;
            int sequence;
            if(f>>sequence && (sequence==0 || sequence==1))a.sequence=sequence;
            if(!count && a.source==Files)a.source=Synth;
            a.track=wrap(a.track,count);*this=a;
        }
    }
    void save(const fs::path& path)const{
        fs::create_directories(path.parent_path());
        auto temp=path.string()+".tmp";
        std::ofstream f(temp);
        f<<(source==AirPlay?Live:source)<<" "<<track<<" "<<preset<<" "<<depth<<" "<<orbit<<" "<<size<<" "<<nearLights<<" "<<sequence<<"\n";f.close();
        if(f)fs::rename(temp,path);
    }
};

struct Output {
    SDL_AudioDeviceID id=0;
    bool playing=false;
    unsigned resumePairs=0;
    int empty=0;
    uint64_t pairs=0;
    std::deque<Block> pending;
    bool open(){
        if(id)return true;
        SDL_AudioSpec spec{};
        spec.freq=44100;spec.format=AUDIO_S16SYS;spec.channels=2;spec.samples=512;
        id=SDL_OpenAudioDevice(nullptr,0,&spec,nullptr,0);
        if(!id)std::cerr<<"[vlm] audio "<<SDL_GetError()<<"\n";
        return id!=0;
    }
    void pause(){
        if(id && playing){
            SDL_PauseAudioDevice(id,1);
            resumePairs=SDL_GetQueuedAudioSize(id)/4;
            SDL_ClearQueuedAudio(id);
        }
        playing=false;
    }
    void reset(){
        pause();if(id)SDL_ClearQueuedAudio(id);
        resumePairs=0;pending.clear();
    }
    ~Output(){if(id)SDL_CloseAudioDevice(id);}
    void restore(){
        unsigned count=unsigned(pending.size())*735;
        if(!resumePairs || resumePairs>count)return;
        unsigned skip=count-resumePairs;
        for(const auto& block:pending){
            if(skip>=735){skip-=735;continue;}
            if(SDL_QueueAudio(id,block.data()+2*skip,(735-skip)*4))throw std::runtime_error(SDL_GetError());
            skip=0;
        }
        resumePairs=0;
    }
    void queue(const Block& block){
        if(SDL_QueueAudio(id,block.data(),sizeof block))throw std::runtime_error(SDL_GetError());
        pending.push_back(block);pairs+=735;
    }
    void play(){
        if(!playing){SDL_PauseAudioDevice(id,0);playing=true;}
    }
};

struct Player {
    const std::vector<fs::path>& files;
    Machine machine;
    Output output;
    Monitor monitor;
    Receiver receiver;
    int retry=0;
    Music music;
    Track track;
    int source=-1,index=-1;
    bool available=false;
    uint64_t liveSignal=0;
    explicit Player(const std::vector<fs::path>& paths,int effect):files(paths),machine(effect){}
    bool decode(Block& block){
        if(source==Synth){music.render(block);return true;}
        // Continue a partial block into the next song. Bound retries on bad input.
        int offset=0;
        for(int attempts=0;attempts<=int(files.size()) && attempts<32 && offset<735;attempts++){
            if(!track.convert)track.open(files.at(index));
            int got=track.read(block.data()+offset*2,735-offset);
            offset+=got;
            if(offset<735){track.close();index=wrap(index+1,int(files.size()));}
        }
        return offset>0;
    }
    void suspend(){
        output.pause();monitor.close();receiver.close();
    }
    bool step(const Settings& s,int liveTicks){
        if(s.source!=source || (s.source==Files && s.track!=index)){
            output.reset();monitor.close();receiver.close();track.close();retry=0;
            index=s.track;source=s.source;available=false;
        }
        if(source>=Live){
            if(source==AirPlay && !receiver.poll())available=false;
            for(int i=0;i<liveTicks;i++){
                Block pcm{};
                available=monitor.poll(pcm) && (source!=AirPlay || receiver.started);
                if(std::any_of(pcm.begin(),pcm.end(),[](int16_t n){return abs(int(n))>12;}))++liveSignal;
                machine.advance(pcm,s.preset,s.pad,s.sequence!=0);
            }
            return liveTicks>0;
        }
        if(retry>0){retry-=liveTicks;return false;}
        if(!output.open()){retry=120;available=false;return false;}
        // The hardware clock drives the synth and files. Only advance the VLM
        // when the corresponding PCM leaves the queue, even on a slow display.
        output.restore();
        unsigned queued=SDL_GetQueuedAudioSize(output.id)/4;
        if(!queued && output.playing)++output.empty;
        bool changed=false;
        while(!output.pending.empty() && queued<=(output.pending.size()-1)*735){
            machine.advance(output.pending.front(),s.preset,s.pad,s.sequence!=0);
            output.pending.pop_front();changed=true;
        }
        while(output.pending.size()<4){
            Block pcm{};
            available=decode(pcm);
            if(!available){retry=120;break;}
            output.queue(pcm);
        }
        if(!output.pending.empty())output.play();else output.pause();
        return changed;
    }
};

#ifdef LIGHT_NEON
// Keep the 60 Hz scene clock independent of the audio callback granularity.
// Centre the 120 Hz samples between tick boundaries so sub-ms prediction
// jitter cannot turn a pair of two-frame holds into a one- and three-frame hold.
struct NeonClock {
    double phase=.25;
    int advance(double elapsed,bool running){
        if(!running){phase=.25;return 0;}
        phase+=elapsed*60;
        int ticks=int(phase);
        phase-=ticks;
        return ticks;
    }
};
#endif

struct Worker {
    Player player;
    std::mutex mutex;
    std::condition_variable wake;
    bool running=true,active=false,newScene=false,available=false;
    Settings request;
    int pending=0,skipped=0;
    unsigned generation=0;
    Scene ready;
#ifdef LIGHT_NEON
    // A 735-sample tick may become audible on either of two adjacent
    // 512-sample callbacks. Allow one early successor without blocking audio.
    Scene following;
    bool buffered=false;
    int overflow=0;
#endif
    // VLM_TIMING=1 logs slow worker steps.
    const bool timing=std::getenv("VLM_TIMING") && *std::getenv("VLM_TIMING")=='1';
    std::exception_ptr failure;
    std::thread worker;
    explicit Worker(const std::vector<fs::path>& files,const Settings& initial)
        :player(files,initial.preset),request(initial),worker([this]{run();}){}
    void stop(){
        {std::lock_guard guard(mutex);running=false;}
        wake.notify_one();if(worker.joinable())worker.join();
    }
    ~Worker(){stop();}
    bool takeLocked(Scene& frame){
        if(!newScene)return false;
        std::swap(ready,frame);
        newScene=false;
#ifdef LIGHT_NEON
        if(buffered){std::swap(ready,following);newScene=true;buffered=false;}
#endif
        return true;
    }
#ifdef LIGHT_NEON
    // Poll a completed snapshot without waking or advancing the player.
    bool takeReady(Scene& frame,int due){
        std::lock_guard guard(mutex);
        if(failure)std::rethrow_exception(failure);
        // Recover elapsed ticks after a display stall. The stream keeps
        // every intervening GX command, even if snapshots are combined.
        if(due>1 && buffered){std::swap(ready,following);buffered=false;}
        return takeLocked(frame);
    }
#endif
    bool sync(Settings& s,bool focused,int ticks,Scene& frame,bool& ok,bool deferScene=false){
        std::lock_guard guard(mutex);
        if(failure)std::rethrow_exception(failure);
        // A playlist advance is published with the next completed snapshot.
        if(s.source==Files && request.source==Files && s.track==lastTrack)s.track=request.track;
        lastTrack=s.track;
        bool next=focused && !s.paused;
        if(active!=next || s.source!=request.source || s.track!=request.track || s.preset!=request.preset){
            ++generation;newScene=false;
#ifdef LIGHT_NEON
            buffered=false;
#endif
            if(s.source!=request.source || s.track!=request.track)available=false;
        }
        request=s;active=next;
        if(!active)pending=0;
        else {pending+=ticks;if(pending>5){if(s.source>=Live)skipped+=pending-5;pending=5;}}
        wake.notify_one();ok=available;
        // During Neon playback, let the worker publish the freshest snapshot
        // right up to the end of presentation. GX commands stay ordered.
        return !deferScene && takeLocked(frame);
    }
    int lastTrack=-1;
    void run()try{
        Scene work;
        std::unique_lock lock(mutex);
        while(running){
            if(!active){
                lock.unlock();player.suspend();lock.lock();
                wake.wait(lock,[&]{return active || !running;});continue;
            }
            auto epoch=generation;
            Settings s=request;int ticks=pending;pending=0;
            lock.unlock();
            auto began=std::chrono::steady_clock::now();
            bool changed=player.step(s,ticks);
            if(changed)player.machine.snapshot(work);
            if(timing){
                double ms=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-began).count();
                if(ms>12)std::cerr<<"[timing] worker "<<ms<<" ms ticks="<<ticks<<" at "<<player.machine.ticks<<"\n";
            }
            lock.lock();
            // A seek, pause or focus change can overlap file or bus work.
            if(epoch!=generation)continue;
            available=player.available;
            if(s.source==Files && request.source==Files && s.track==request.track)request.track=player.index;
            if(changed){
#ifdef LIGHT_NEON
                if(newScene){
                    // Under sustained overload retain the two newest snapshots.
                    if(buffered){std::swap(ready,following);++overflow;}
                    std::swap(following,work);buffered=true;
                }else
#endif
                {std::swap(ready,work);newScene=true;}
            }
            if(active && running && !pending)wake.wait_for(lock,std::chrono::milliseconds(6));
        }
        lock.unlock();player.suspend();
    }catch(...){
        player.suspend();std::lock_guard lock(mutex);failure=std::current_exception();
    }
};
}
