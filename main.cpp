#include <csignal>
#include <random>
#include <deque>
#include <algorithm>
#include <cstring>
#include "headset.h"
#include "controls.h"

using namespace light;
using Clock=std::chrono::steady_clock;
static volatile std::sig_atomic_t stopping=0;
static int setting(const char* key){
    auto v=std::getenv(key);return v?std::atoi(v):0;
}

struct Input {
    double view=0,repeat=0;
    int held=0;
    bool update(Controls& c,Settings& s,double dt,int count){
        bool recentre=false;
        if(c.pressed[Controls::Center]){
            recentre=view<1 && view+dt>=1;view+=dt;
        }else{
            if(view>0 && view<1)s.panel=false;
            view=0;
        }
        if(c.changed[Controls::Menu])s.panel=!s.panel;
        if(c.changed[Controls::Back])s.panel=false;
        if(c.changed[Controls::Play])s.paused=!s.paused;
        int change=c.changed[Controls::Next]-c.changed[Controls::Prev];
        if(change)s.preset=wrap(s.preset+change,int(effects().size()));
        int key=0;s.pad=0;
        auto direction=[](float n){return (n>.55f)-(n<-.55f);};
        if(c.pressed[Controls::Grip])key=direction(c.rx)*3;
        else if(s.panel)key=abs(c.x)>abs(c.y)?direction(c.x):direction(c.y)*2;
        else{
            s.pad=(c.x<-.32f?vlm_pad::kLeft:c.x>.32f?vlm_pad::kRight:0)|
                  (c.y<-.32f?vlm_pad::kDown:c.y>.32f?vlm_pad::kUp:0);
        }
        repeat-=dt;
        if(key && (key!=held || repeat<=0)){
            repeat=key==held?.145:.38;
            if(abs(key)==3)s.size=std::clamp(s.size+5*(key/3),50,200);
            else if(abs(key)==2)s.navigate(-key/2);
            else s.change(key,count);
        }
        held=key;return recentre;
    }
};

static void capture(Settings s,const std::vector<fs::path>& files){
    auto machine=std::make_unique<Machine>(s.preset);
#ifdef LIGHT_NEON
    // Optional diagnostic for the offline renderer only. Record the small
    // grid just after each update so the check sees the actual GPU history.
    std::ofstream contour;
    if(setting("NEON_TRACE"))contour.open("relief.bin",std::ios::binary);
#endif
    Music music;Block pcm{};Scene scene;Renderer renderer;
    int ticks=std::clamp(setting("VLM_TICKS"),0,3600);
    for(int i=0;i<(ticks?ticks:180);i++){music.render(pcm);machine->advance(pcm,s.preset,0);
#ifdef LIGHT_NEON
        renderer.replay(*machine->source.stream,machine->ticks);
        if(contour.is_open()){
            std::array<float,NeonRelief::width*NeonRelief::height*4> field;
            glActiveTexture(GL_TEXTURE10);
            glBindTexture(GL_TEXTURE_2D,renderer.neon.relief.field[0]);
            glGetTexImage(GL_TEXTURE_2D,0,GL_RGBA,GL_FLOAT,field.data());
            contour.write(reinterpret_cast<const char*>(field.data()),sizeof field);
            if(!contour)throw std::runtime_error("Neon trace write failed");
        }
#endif
    }
    machine->snapshot(scene);
    renderer.upload(scene);
#ifndef LIGHT_NEON
    std::cerr<<"[vlm] wave segments="<<scene.waves.size()<<" flights="<<scene.flights.size()
             <<" joined="<<scene.joined<<" strips="<<scene.strokes.size()<<" spin="<<machine->layers.spin<<" coverage="<<scene.coverage<<"\n";
#endif
#ifdef LIGHT_NEON
    // Inspect actual contributing colours at the same guest texel. Multiple
    // contributions here must arrive at different angles in the two eyes.
    auto& t=renderer.neon.images.at(1);
    std::vector<unsigned char> pixels(t.w*t.h*4),n(t.w*t.h);
    glActiveTexture(GL_TEXTURE10);
    std::cerr<<"[neon] near/mid/far RGB sums";
    for(auto layer:{t.layers[0],t.layers[1],t.id}){
        glBindTexture(GL_TEXTURE_2D,layer);
        glGetTexImage(GL_TEXTURE_2D,0,GL_RGBA,GL_UNSIGNED_BYTE,pixels.data());
        uint64_t sum=0;
        for(size_t i=0;i<n.size();++i){
            int l=pixels[4*i]+pixels[4*i+1]+pixels[4*i+2];
            sum+=l;n[i]+=l>15;
        }
        std::cerr<<" "<<sum;
    }
    std::cerr<<" overlap "<<std::count_if(n.begin(),n.end(),[](int x){return x>=2;})<<"\n";
#endif
    renderer.settings(s,files,true);
    // Match the two headset targets' viewport origins. Offsetting one viewport
    // changes rasterisation rounding even for a zero-IPD diagnostic.
    std::vector<char> p(1800*900*3);
    glPixelStorei(GL_PACK_ROW_LENGTH,1800);
    for(int i=0;i<2;i++){
        vr_view_t v={{{0,0,0,1},{i?.032f:-.032f,0,0}},{-.78f,.78f,.78f,-.78f}};
        vr_quat_from_yaw(setting("VLM_YAW")*pi/180,v.pose.orientation);
        if(setting("VLM_SAME_EYE"))v.pose.position[0]=0;
        renderer.eye(v,0,900,900);
        glReadPixels(0,0,900,900,GL_RGB,GL_UNSIGNED_BYTE,p.data()+2700*i);
    }
    glPixelStorei(GL_PACK_ROW_LENGTH,0);
    std::ofstream f("pair.ppm",std::ios::binary);
    f<<"P6\n1800 900\n255\n";
    for(int y=899;y>=0;y--)f.write(p.data()+y*5400,5400);
    if(!f || glGetError()!=GL_NO_ERROR)throw std::runtime_error("Capture failed");
    std::cerr<<"[vlm] depth samples="<<scene.spatial<<" model="<<scene.models<<" lights="<<scene.lights.size()<<"\n";
}

// Random Blend: while music is playing, hold each preset for a while and then
// move to a random one on the next strong bass hit. Recent picks are skipped.
struct Sequencer {
    // VLM_SEQUENCE_SEED repeats a sequence for timing checks.
    std::mt19937 rng{setting("VLM_SEQUENCE_SEED")?unsigned(setting("VLM_SEQUENCE_SEED")):std::random_device{}()};
    double heard=0,dwell=0;
    float average=0,previous=0;
    std::deque<int> recent;
    int last=-1;
    double test=setting("VLM_SEQUENCE_SECONDS");
    void restart(){
        heard=0;
        dwell=test>0?test:std::uniform_real_distribution<double>(24,44)(rng);
    }
    void update(Settings& s,const Scene& frame,double dt,bool running){
        int count=int(effects().size());
        if(s.preset!=last){
            // A manual change or the start of the sequence restarts the timer.
            if(last>=0 || !dwell)restart();
            recent.push_back(s.preset);
            while(int(recent.size())>std::min(8,count/2))recent.pop_front();
            last=s.preset;
        }
        if(!s.sequence || !running)return;
        if(frame.energy>.03f)heard+=dt;
        // The bands are log-compressed, so a 15% rise above the recent
        // average marks a kick. The built-in track gives about two a second.
        float bass=frame.bass;
        bool hit=bass>.1f && bass>average*1.15f && bass>previous;
        average=std::lerp(average,bass,.05f);previous=bass;
        if(heard<dwell || !(hit || heard>dwell+10))return;
        int next=s.preset;
        for(int tries=0;tries<32 && (next==s.preset || std::count(recent.begin(),recent.end(),next));tries++)
            next=std::uniform_int_distribution<int>(0,count-1)(rng);
        std::cerr<<"[vlm] sequence "<<s.preset<<" -> "<<next<<" after "<<heard<<" s\n";
        s.preset=next;
    }
};

static void session(SDL_Window* win,Settings& s,const std::vector<fs::path>& files,const fs::path& config){
    Headset headset;headset.init(win);
    auto& xr=headset.xr;
    Controls controls;controls.init(xr);
    Renderer renderer;
    auto worker=std::make_unique<Worker>(files,s);
    int seconds=setting("VLM_SECONDS"),probe=setting("VLM_CAPTURE");
    bool ok=false,captured=false;
    int frames=0,missed=0,failed=0,steady=0,late=0;
    int64_t firstSteady=0,lastSteady=0;
    size_t peakLights=0;
    int minNear=Volume::limit,maxNear=0;
    int64_t prev=0;
    uint32_t recentres=0;
    double activeTime=0;
#ifdef LIGHT_NEON
    NeonClock clock;
#else
    double phase=0;
#endif
    auto start=Clock::now();
    Scene frame;
#ifdef LIGHT_NEON
    int staged=0,uploads=0,gaps[3]{},combined=0;
    uint64_t shownTick=0;
    int64_t shownTime=0;
#endif
    const bool timing=setting("VLM_TIMING")==1;
    auto upload=[&]{
#ifdef LIGHT_NEON
        ++uploads;
#endif
        auto began=Clock::now();
        renderer.upload(frame);
        if(timing){
            double ms=std::chrono::duration<double,std::milli>(Clock::now()-began).count();
            if(ms>4)std::cerr<<"[timing] upload "<<ms<<" ms at "<<frame.tick<<"\n";
        }
        if(seconds && frame.tick>=Volume::life){
            peakLights=std::max(peakLights,frame.lights.size());
            int near=0;
#ifdef LIGHT_NEON
            const auto& moving=frame.lights;
#else
            const auto& moving=frame.flights;
#endif
            for(const auto& v:moving)
                near+=v.now.length()<=.75f && v.strength>.15f;
            minNear=std::min(minNear,near);maxNear=std::max(maxNear,near);
        }
    };
    Input input;
    Sequencer sequencer;
    while(!stopping){
        SDL_Event event;
        while(SDL_PollEvent(&event))if(event.type==SDL_QUIT)stopping=1;
        vr_xr_poll_events(&xr);
        if(xr.exit_requested || stopping)break;
        if(seconds && (activeTime>=seconds ||
            std::chrono::duration<double>(Clock::now()-start).count()>seconds+8))break;
        if(!vr_xr_frame_begin(&xr)){
            worker->sync(s,false,0,frame,ok);
            prev=0;input={};SDL_Delay(5);continue;
        }
        bool active=vr_xr_sim_active(&xr);
        int64_t now=xr.frame.predicted_display_time,period=xr.frame.predicted_display_period;
        auto dt=active && prev?std::max<int64_t>(0,now-prev):0;
        if(dt && period>0)missed+=std::max(0,int((dt+period/2)/period)-1);
        prev=active?now:0;
        double elapsed=dt*1e-9;
        activeTime+=elapsed;
        controls.poll(xr,active);
        if(!active)input={};
        else if(input.update(controls,s,elapsed,int(files.size()))){
            headset.recenter=true;controls.pulse(xr);
        }
        if(xr.recentre_requests!=recentres && now>=xr.local_recentre_time){
            recentres=xr.recentre_requests;headset.recenter=true;
        }
#ifdef LIGHT_NEON
        int ticks=clock.advance(elapsed,active && !s.paused);
#else
        phase=active && !s.paused?phase+elapsed*60:0;
        int ticks=int(phase);phase-=ticks;
#endif
        // Bootstrap an empty renderer immediately. Once a scene exists, keep
        // feedback work off the path between fresh tracking and eye release.
#ifdef LIGHT_NEON
        bool deferScene=renderer.sky!=0;
#else
        constexpr bool deferScene=false;
#endif
        sequencer.update(s,frame,elapsed,active && ok && !s.paused);
        if(worker->sync(s,active,ticks,frame,ok,deferScene))upload();
        renderer.settings(s,files,ok,headset.locate(renderer),elapsed,active);
        bool dump=probe && !captured && activeTime>=probe && active;
        auto drawStart=Clock::now();
        bool drawn=headset.draw(renderer,dump);
        if(timing){
            double ms=std::chrono::duration<double,std::milli>(Clock::now()-drawStart).count();
            if(ms>9)std::cerr<<"[timing] draw "<<ms<<" ms at "<<frame.tick<<"\n";
        }
        if(drawn){
            if(active)++frames;
            if(seconds && active && activeTime>=1.5){
                if(!firstSteady)firstSteady=now;
                else if(period>0)late+=std::max(0,int((dt+period/2)/period)-1);
                ++steady;lastSteady=now;
#ifdef LIGHT_NEON
                if(frame.tick!=shownTick){
                    if(shownTime && period>0){
                        auto n=(now-shownTime+period/2)/period;
                        ++gaps[std::clamp<int64_t>(n,1,3)-1];
                        if(frame.tick>shownTick+1)++combined;
                    }
                    shownTick=frame.tick;shownTime=now;
                }
#endif
            }
            if(dump)captured=true;
#ifdef LIGHT_NEON
            // Both eyes have been released and xrEndFrame has returned.
            // Let offscreen GX work run during the next xrWaitFrame. View
            // tracking and uniforms are still evaluated just before drawing.
            if(ticks>0 && worker->takeReady(frame,ticks)){
                upload();
                glFlush();
                ++staged;
            }
#endif
        }else if(active)++failed;
    }
    worker->stop();
    if(captured)for(int i=0;i<2;i++)headset.readback[i].save(i);
    auto& p=worker->player;
    std::cerr<<"[vlm] active="<<activeTime<<" frames="<<frames<<" Hz="<<frames/std::max(.001,activeTime)
             <<" missed="<<missed<<" failed="<<failed<<" ticks="<<p.machine.ticks
             <<" skipped="<<worker->skipped<<" queue-empty="<<p.output.empty<<" queued="<<p.output.pairs
             <<" monitor="<<p.monitor.pairs<<" signal="<<p.liveSignal<<" source="<<s.source
             <<" preset="<<s.preset<<" capture="<<captured<<" ready="<<ok<<"\n";
#ifdef LIGHT_NEON
    if(seconds)std::cerr<<"[neon] staged="<<staged<<" bootstrap="<<uploads-staged
                        <<" scene gaps 1/2/3+="<<gaps[0]<<"/"<<gaps[1]<<"/"<<gaps[2]
                        <<" combined="<<combined<<" overflow="<<worker->overflow<<"\n";
#endif
    if(steady>1 && lastSteady>firstSteady){
        std::cerr<<"[vlm] steady after=1.5s frames="<<steady<<" Hz="
                 <<(steady-1)*1e9/(lastSteady-firstSteady)<<" missed="<<late
                 <<" peak-lights="<<peakLights<<" source-lights-within-75cm="
                 <<(maxNear?minNear:0)<<".."<<maxNear<<"\n";
    }
    if(!seconds)s.save(config);
}
static int run(int argc,char** argv){
    bool offline=argc>1 && !std::strcmp(argv[1],"--capture");
    auto home=fs::path(std::getenv("HOME")?std::getenv("HOME"):".");
    auto xdg=std::getenv("XDG_CONFIG_HOME");
    auto config=(xdg?fs::path(xdg):home/".config")/configDir/"settings";
    auto files=library(argc>2?fs::path(argv[2]):home/"Music");
    Settings s;
    if(!offline && !setting("VLM_SECONDS"))s.load(config,int(files.size()));
    else {
        s.preset=wrap(setting("VLM_EFFECT"),int(effects().size()));
        s.panel=setting("VLM_PANEL");
        if(std::getenv("VLM_SIZE"))s.size=std::clamp(setting("VLM_SIZE"),50,200);
        if(std::getenv("VLM_RIBBONS"))s.orbit=std::clamp(setting("VLM_RIBBONS"),0,100);
        if(std::getenv("VLM_DEPTH"))s.depth=std::clamp(setting("VLM_DEPTH"),0,150);
        if(std::getenv("VLM_NEAR"))s.nearLights=std::clamp(setting("VLM_NEAR"),0,100);
        s.source=std::clamp(setting("VLM_SOURCE"),int(Synth),int(AirPlay));
        if(setting("VLM_SEQUENCE_SECONDS")>0)s.sequence=1;
        if(s.source==Files && files.empty())throw std::runtime_error("No music files");
    }
    if(SDL_Init(SDL_INIT_VIDEO|(offline?0:SDL_INIT_AUDIO)))throw std::runtime_error(SDL_GetError());
    std::signal(SIGINT,[](int){stopping=1;});std::signal(SIGTERM,[](int){stopping=1;});
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION,3);SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION,3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK,SDL_GL_CONTEXT_PROFILE_CORE);
    auto win=SDL_CreateWindow(title,0,0,offline?1800:64,offline?900:64,
                              SDL_WINDOW_OPENGL|SDL_WINDOW_HIDDEN);
    if(!win)throw std::runtime_error(SDL_GetError());
    auto gl=SDL_GL_CreateContext(win);
    if(!gl)throw std::runtime_error(SDL_GetError());
    glewExperimental=GL_TRUE;if(glewInit()!=GLEW_OK)throw std::runtime_error("GLEW failed");
    glGetError();SDL_GL_SetSwapInterval(0);
    if(offline)capture(s,files);else session(win,s,files,config);
    SDL_GL_DeleteContext(gl);SDL_DestroyWindow(win);return 0;
}
int main(int argc,char** argv)try{
    if(mpg123_init()!=MPG123_OK)throw std::runtime_error("MP3 init failed");
    int result=run(argc,argv);
    mpg123_exit();SDL_Quit();return result;
}catch(const std::exception& e){
    std::cerr<<"[vlm] "<<e.what()<<"\n";mpg123_exit();SDL_Quit();return 1;
}
