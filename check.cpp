#include "player.h"
#include <set>
using namespace light;
static void require(bool pass,const std::string& what){
    if(!pass)throw std::runtime_error(what);
}

static void gallery(){
    auto m=std::make_unique<Machine>(0);
    Music music;Scene scene;Block pcm{};
    std::set<std::string> names;
    int points=0,models=0,highest=0,maxIndex=-1;
    std::vector<std::pair<int,int>> peaks;
    size_t samples=0,strokes=0,echos=0;
    size_t peakStrokes=0,peakSegments=0;
    for(int i=0;i<int(effects().size());i++){
        auto name=effect_name(effects()[i]);
        require(names.insert(name).second,name);
        int lit=0,peak=0;
        for(int t=0;t<90;t++){
            music.render(pcm);m->advance(pcm,i,0);
            if(t%10!=9)continue;
            m->snapshot(scene);
            require(scene.picture.size()==width*height,name+" geometry");
            require(scene.objects>=scene.sky && scene.mesh.size()>size_t(scene.objects),name+" layers");
            lit+=std::count_if(scene.picture.begin(),scene.picture.end(),[](auto p){return p&0xffffff;});
            points+=scene.spatial;models+=scene.models;
            peakStrokes=std::max(peakStrokes,scene.strokes.size());
            peakSegments=std::max(peakSegments,scene.waves.size());
            constexpr int maximum=Wave::limit*((Wave::life+Wave::interval-1)/Wave::interval);
            require(scene.waves.size()<=maximum,"unbounded contour geometry");
            for(auto& e:scene.waves){
                for(auto p:{e.a,e.b,e.tailA,e.tailB,e.previousA,e.previousB,e.oldTailA,e.oldTailB})
                    if(!(p.length()>.06f && p.length()<9.1f))throw std::runtime_error(name+" invalid contour");
                if(!(e.energy>=0 && e.energy<=1.1f) || !std::isfinite(e.colour.length()))
                    throw std::runtime_error(name+" contour light");
            }
            auto& starts=scene.sectors.start;
            require(starts.front()==0 && starts.back()==int(scene.strokes.size()),"sector bounds");
            for(int j=0;j<Sectors::count;j++)for(int k=starts[j];k<starts[j+1];k++)
                if(Sectors::index(scene.strokes[k],width)!=j)throw std::runtime_error("wrong stroke sector");
            int moved=0;
            for(auto span:scene.strokes){
                if(std::min(span.radius,span.right)<.5f || std::max(span.radius,span.right)>9.f)throw std::runtime_error(name+" stroke range");
                for(auto r:{span.radius,span.right,span.bottomLeft,span.bottomRight})
                    if(!(r>=.5f && r<=9.01f))throw std::runtime_error(name+" invalid corner");
                int i=int(span.y)*width+int(span.x);
                for(int x=0;x<int(span.width);++x,++i){
                    if(!scene.picture.at(i) || scene.back.at(i) || !m->field.ranges.at(i))
                        throw std::runtime_error(name+" duplicate or missing source pixel");
                    ++moved;
                    if(m->field.layers[i].age)++echos;
                }
            }
            int joined=0;
            for(int i=0;i<width*height;i++)if(m->field.ranges[i] && scene.back[i]){
                if(!Layers::joined(m->field.layers[i]) || scene.picture[i]!=scene.back[i])
                    throw std::runtime_error(name+" invalid feedback texel");
                ++joined;++echos;++moved;
            }
            require(joined==scene.joined,"missing feedback texel");
            require(moved==scene.spatial+scene.models,name+" incomplete strokes");
            strokes+=moved;
            require(scene.tick==m->ticks && scene.lights.size()<=Volume::limit,"volume capacity");
            for(const auto& light:scene.lights){
                float r=light.now.length();
                require(r>.4f && r<3.f && light.radius>0 && light.strength>=0 &&
                        std::isfinite(light.tint.length()),"light bounds");
                ++samples;
            }
            peak=std::max(peak,int(scene.mesh.size()));
            if(int(scene.mesh.size())>highest){highest=int(scene.mesh.size());maxIndex=i;}
        }
        require(lit>0,name+" stayed dark");
        peaks.emplace_back(peak,i);
    }
    std::sort(peaks.rbegin(),peaks.rend());
    std::cout<<"volume samples="<<samples<<" highest mesh counts";
    for(int i=0;i<3;i++)std::cout<<" ["<<peaks[i].second<<"] "<<peaks[i].first;
    std::cout<<"\n";
    require(echos && echos<strokes,"missing feedback or fresh strokes");
    require(peakSegments>0,"empty contours");
    std::cout<<"peak wave segments="<<peakSegments<<"\n";
    std::cout<<"projected pixels="<<strokes<<" aged="<<echos<<" peak strips="<<peakStrokes<<"\n";
    require(points && models && names.size()==69,"incomplete gallery");
    std::cout<<"effects="<<names.size()<<" 3D samples="<<points<<" 2D samples="<<models
             <<" peak vertices="<<highest<<" effect index="<<maxIndex<<"\n";
}
static void volume(){
    LightClock clock;
    require(clock.step(20,0,true)==1,"volume clock origin");
    require(clock.step(20,1./120,true)==1.5f,"half sample");
    require(clock.step(20,10,false)==1.5f,"volume pause");
    require(clock.step(21,1./120,true)==1,"volume resume");
    auto m=std::make_unique<Machine>(0);
    Music music;Block pcm{};Scene scene;
    std::array<Vec,Volume::paths> prev{};
    float closest=10,maxSpeed=0;
    int fewest=Volume::limit;
    for(int t=0;t<480;t++){
        music.render(pcm);
        m->advance(pcm,t<320?0:53,0);
        m->volume.snapshot(scene.lights);
        if(t<Volume::life)continue;
        int octants[8]{},near=0;
        for(const auto& v:scene.lights){
            if(!v.point || v.strength<.15f || v.tint.length()<.1f)continue;
            auto r=v.now.length();
            closest=std::min(closest,r);
            if(r>.75f)continue;
            ++near;
            ++octants[(v.now.x>0)+2*(v.now.y>0)+4*(v.now.z>0)];
        }
        require(*std::min_element(octants,octants+8)>0,"missing nearby octant");
        fewest=std::min(fewest,near);
        for(int i=0;i<Volume::paths;i++){
            auto& head=scene.lights[i*Volume::strands*Volume::memory];
            if(t>Volume::life)require((head.last-prev[i]).length()<.00001f,"broken trail history");
            maxSpeed=std::max(maxSpeed,(head.now-head.last).length()*60);
            prev[i]=head.now;
        }
    }
    require(closest>.45f && closest<.55f && maxSpeed<7,"motion bounds");
    std::cout<<"closest="<<closest<<" m, nearby particles min="<<fewest
             <<" peak head speed="<<maxSpeed<<" m/s, all octants covered\n";
    Settings s;s.row=5;s.change(1,0);
    require(s.nearLights==90,"near lights setting");
    for(int i=0;i<20;i++)s.change(-1,0);
    require(!s.nearLights,"near lights off");
}
static void response(){
    auto m=std::make_unique<Machine>(0);
    Music music;Block pcm{};Scene scene;
    for(int i=0;i<75;i++)m->advance(pcm,0,0);
    m->snapshot(scene);
    require(*std::max_element(m->levels.begin(),m->levels.end())==0,"silent spectrum");
    require(scene.flights.empty() && scene.accent==0,"lights during silence");
    require(scene.waves.empty(),"wave during silence");
    m=std::make_unique<Machine>(0);
    for(int i=0;i<75;i++){music.render(pcm);m->advance(pcm,0,0);}
    require(*std::max_element(m->levels.begin(),m->levels.end())>.1,"sound spectrum");
    require(m->engine.Picture()!=scene.picture,"VLM unresponsive to music");
    m->snapshot(scene);
    int front=0,rear=0,near=0;
    for(auto& v:scene.flights){
        if(v.strength<=0)continue;
        front+=v.now.z<0;rear+=v.now.z>0;near+=v.now.length()<.75f;
    }
    require(front && rear && near && scene.accent>0,"missing music-driven fly-through");
    std::cout<<"source lights at tick 75: front="<<front<<" back="<<rear<<" near="<<near<<"\n";
    Settings s;s.change(1,0);require(s.source==Live,"empty library");
    s.navigate(1);require(s.row==2,"track skip");
    s.change(-1,0);require(s.preset==68,"previous effect");
    s.navigate(-1);s.change(-1,2);s.navigate(1);s.change(-1,2);
    require(s.source==Files && s.track==1,"file selection");
}
static void visibility(){
    const float fov[]={-.93f,.88f,.84f,-.92f};
    int rejected=0;
    for(int step=0;step<96;step++){
        float a=step*Volume::tau/96,c=std::cos(a),s=std::sin(a);
        float p=.62f*std::sin(3*a),u=std::cos(p),v=std::sin(p);
        float r[]={c,0,-s, s*v,u,c*v, s*u,-v,c*u};
        float eye[]={.21f*s,.16f*c,.28f*std::cos(5*a)};
        Sectors::View view(r,eye,fov,width);
        for(int side:{-1,1})for(int i=0;i<Sectors::count;i++){
            if(view.visible(i,side))continue;
            ++rejected;
            // Probe the tent edges as well as the sector interior.
            for(float dx:{-5.5f,0.f,5.5f})for(float t:{0.f,.5f,1.f}){
                float lon=((i+t)/Sectors::count+dx/width-.5f)*pi;
                for(float lat:{-1.005f,-.5f,0.f,.5f,1.005f})for(float radius:{.5f,1.f,9.f}){
                    float x=radius*std::sin(lon)*std::cos(lat)-eye[0];
                    float y=radius*std::sin(lat)-eye[1];
                    float z=radius*side*std::cos(lon)*std::cos(lat)-eye[2];
                    float h=c*x-s*z,k=s*v*x+u*y+c*v*z,d=-s*u*x+v*y-c*u*z;
                    if(d>0 && h>d*std::tan(fov[0]) && h<d*std::tan(fov[1]) &&
                       k>d*std::tan(fov[3]) && k<d*std::tan(fov[2]))
                        throw std::runtime_error("culled visible mark");
                }
            }
        }
    }
    require(rejected>0,"no sectors culled");
}
static void feedback(){
    auto m=std::make_unique<Machine>(16);
    Music music;Block pcm{};Scene scene;
    size_t front=0,near=0,rear=0;
    float nearest=9,farthest=0;
    uint64_t hash=0;
    for(int t=1;t<=180;t++){
        music.render(pcm);m->advance(pcm,16,0);
        for(auto pixel:m->engine.Picture())hash=hash*1099511628211ULL+pixel;
        if(t%2)continue;
        m->snapshot(scene);
        for(auto& s:scene.waves){
            if(s.energy<.1f)continue;
            front+=s.a.z<-.6f;near+=s.a.length()<.85f;rear+=s.a.z>.6f;
        }
        if(t==180){
            require(scene.joined>width*height/2,"dense feedback missed the shared surface");
            nearest=scene.closest;farthest=scene.farthest;
        }
        if(t==180)for(auto& s:scene.strokes){
            nearest=std::min(nearest,s.radius);farthest=std::max(farthest,s.radius);
        }
    }
    require(front && near && rear,"incomplete wave traversal");
    require(farthest-nearest>.4f && std::abs(m->layers.spin)>.04f,"flat feedback");
    require(!m->layers.waves.empty(),"no attack in music");
    auto wave=m->layers.waves.front();
    wave.age=40;
    std::vector<Wave::Span> older,later;
    wave.snapshot(older);
    wave.age+=2;wave.snapshot(later);
    require(!older.empty() && older.size()==later.size(),"lost moving contour");
    for(size_t i=0;i<older.size();i++){
        require((older[i].a-later[i].previousA).length()<1e-5f &&
                (older[i].b-later[i].previousB).length()<1e-5f &&
                (older[i].tailA-later[i].oldTailA).length()<1e-5f &&
                (older[i].tailB-later[i].oldTailB).length()<1e-5f,"broken contour history");
    }
    std::cout<<"preset 16 source "<<std::hex<<hash<<std::dec<<" feedback range "<<nearest<<".."<<farthest
             <<" m, wave samples front="<<front<<" near="<<near<<" back="<<rear<<"\n";
    m->advance(pcm,0,0);
    for(auto& w:m->layers.waves)require(w.age==0,"wave carried across preset change");
    pcm.fill(0);
    for(int t=0;t<Wave::life+16;t++)m->advance(pcm,0,0);
    require(m->layers.waves.empty(),"waves persisted in silence");
}
static void playlist(const fs::path& path){
    auto files=library(path);
    require(!files.empty(),"no fixtures");
    for(auto& file:files){
        Track track;Block pcm{};
        require(track.open(file),"open "+file.string());
        int pairs=0,peak=0;
        while(auto n=track.read(pcm.data(),735)){
            pairs+=n;
            for(int i=0;i<2*n;i++)peak=std::max(peak,std::abs(int(pcm[i])));
        }
        require(peak>0 && pairs>0,"metadata without audio");
        if(auto expected=std::getenv("VLM_EXPECT_PAIRS"))
            require(pairs==std::atoi(expected),"resampler changed duration");
        std::cout<<suffix(file)<<" pairs="<<pairs<<" peak="<<peak<<"\n";
    }
    auto p=std::make_unique<Player>(files,0);
    if(files.size()>1){
        p->source=Files;p->index=0;
        Block pcm{};
        for(int n=0;n<600 && !p->index;n++)require(p->decode(pcm),"playlist ended");
        require(p->index==1,"playlist advance");
        p->source=-1;
    }
    Settings s;s.source=Files;
    for(int i=0;i<38;i++){p->step(s,1);s.track=p->index;SDL_Delay(5);}
    require(p->machine.ticks>2 && p->output.playing,"SDL queue");
    p->suspend();
    auto before=p->output.resumePairs;
    SDL_Delay(50);
    require(before && !SDL_GetQueuedAudioSize(p->output.id),"focus loss");
    p->step(s,0);
    require(p->output.playing && !p->output.resumePairs && SDL_GetQueuedAudioSize(p->output.id),"resume");
    s.source=Synth;p->step(s,0);
    require(p->output.playing && p->music.sample==4*735,"source change");
}
static void blend(){
    // A sequence change mixes a fresh engine in over Machine::fadeTicks.
    auto m=std::make_unique<Machine>(0);
    Music music;Block pcm{};Scene scene;
    for(int i=0;i<120;i++){music.render(pcm);m->advance(pcm,0,0);}
    auto before=m->engine.Picture();
    music.render(pcm);m->advance(pcm,53,0,true);
    require(m->fading!=nullptr,"blend starts");
    for(int i=1;i<Machine::fadeTicks/2;i++){music.render(pcm);m->advance(pcm,53,0,true);}
    m->snapshot(scene);
    require(scene.picture!=m->engine.Picture() && scene.picture!=m->fading->Picture(),"mid-blend mix");
    for(int i=Machine::fadeTicks/2;i<Machine::fadeTicks;i++){music.render(pcm);m->advance(pcm,53,0,true);}
    require(!m->fading,"blend ends");
    m->snapshot(scene);
    require(scene.picture==m->engine.Picture() && scene.picture!=before,"after blend");
    // Manual changes stay instant.
    music.render(pcm);m->advance(pcm,4,0);
    require(!m->fading,"manual change is instant");
    // The Sequence row toggles and survives a save.
    Settings s;s.row=7;s.change(1,0);
    require(s.sequence==1,"sequence on");
    auto path=fs::temp_directory_path()/"vlm-sequence-test";
    s.save(path);Settings r;r.load(path,0);fs::remove(path);
    require(r.sequence==1,"sequence saved");
    for(int i=0;i<7;i++)s.navigate(1);
    require(s.row==7,"Sequence row reachable");
    std::cout<<"blend ok\n";
}
int main(int argc,char** argv)try{
    if(SDL_Init(SDL_INIT_AUDIO) || mpg123_init()!=MPG123_OK)throw std::runtime_error("audio init");
    response();volume();visibility();feedback();blend();
    if(argc>1)playlist(argv[1]);
    gallery();
    mpg123_exit();SDL_Quit();
    std::cout<<"ok\n";return 0;
}catch(const std::exception& e){
    std::cerr<<e.what()<<"\n";return 1;
}
