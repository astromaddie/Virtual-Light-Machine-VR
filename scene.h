#pragma once
#include "audio.h"
#include "volume.h"
#include <memory>
#ifdef LIGHT_NEON
#include "neon/machine.h"
#include "vlm_pad.h"
#else
#include "vlm_cart.h"
#include "vlm_catalog.h"
#include "vlm_engine.h"
#include "layers.h"
#endif
#include <fstream>
#include <utility>

namespace light {
#ifdef LIGHT_NEON
// The shared renderer allocates two flat upload textures. Neon samples
// its own GX targets directly and needs only complete sampler placeholders.
constexpr int width=1,height=1;
#else
using vlm_catalog::effects;
constexpr int width=vlm_picture::kWidth+128,height=vlm_picture::kHeight;
#endif
struct Vertex {float x,y,z,u,v,r,g,b;};
struct Scene {
    std::vector<uint32_t> picture,back;
    std::vector<Vertex> mesh;
    std::vector<Light> lights;
    uint64_t tick=0;
    float energy=0,bass=0;
    int sky=0,objects=0;
    int spatial=0,models=0;
    void quad(Vertex a,Vertex b,Vertex c,Vertex d){mesh.insert(mesh.end(),{a,b,c,c,d,a});}
    // One continuous panorama. The two side meridians are mirror planes.
#ifdef LIGHT_NEON
    void panorama(std::vector<uint16_t>& indices){
        constexpr int cols=192,rows=96;
        static_assert((cols+1)*(rows+1)<65536);
#else
    void panorama(){
        constexpr int cols=96,rows=48;
#endif
        auto point=[](int x,int y){
            float u=float(x)/cols,v=float(y)/rows,lon=(u-.5f)*2*pi,lat=(.5f-v)*pi;
            return Vertex{9*sinf(lon)*cosf(lat),9*sinf(lat),-9*cosf(lon)*cosf(lat),
                          u*2-.5f,.5f-lat*.5f};
        };
#ifdef LIGHT_NEON
        // Neighbouring triangles use the same stereo ray intersection.
        for(int y=0;y<=rows;y++)for(int x=0;x<=cols;x++){
            mesh.push_back(point(x,y));
            if(!x || !y)continue;
            uint16_t c=uint16_t(mesh.size()-1),b=c-cols-1,a=b-1,d=c-1;
            indices.insert(indices.end(),{a,b,c,c,d,a});
        }
#else
        for(int y=0;y<rows;y++)for(int x=0;x<cols;x++)
            quad(point(x,y),point(x+1,y),point(x+1,y+1),point(x,y+1));
#endif
        sky=int(mesh.size());
    }
#ifdef LIGHT_NEON
    std::shared_ptr<NeonStream> stream;
#else
    std::vector<Stroke> strokes;
    Sectors sectors;
    std::vector<Light> flights;
    std::vector<Wave::Span> waves;
    float coverage=0;
    int joined=0;
    float closest=9,farthest=0;
    // Texture the moving feedback as one continuous surface. A dense
    // preset can otherwise spend two strips per texel per eye on pieces
    // of the same surface. Both meridians share their boundary vertices.
    void shape(const Layers& layers){
        closest=9;farthest=0;
        for(int i=0;i<sky;i++){
            auto& p=mesh[i];
            float u=1.f-std::abs(1.f-std::abs(p.u));
            float r=layers.relief.depth(u,p.v,2.5f);
            if(p.v>=0 && p.v<=1){
                closest=std::min(closest,r);farthest=std::max(farthest,r);
            }
            p.x*=r/9;p.y*=r/9;p.z*=r/9;
        }
    }
    float accent=0;
    void lift(const vlm_space::Field& field,const Layers& layers){
        spatial=models=joined=0;
        back=picture;
        strokes.clear();
        for(int y=0;y<height;y++)for(int x=0;x<width;){
            int first=x,at=y*width+x;
            auto d=field.ranges[at];
            if(!d){++x;continue;}
            auto layer=field.layers[at];
            if(Layers::joined(layer)){
                ++joined;
                ++(d==vlm_space::model?models:spatial);
                ++x;
                continue;
            }
            while(x<width && x-first<Sectors::maxRun){
                int i=y*width+x;
                auto b=field.layers[i];
                if(field.ranges[i]!=d || b.age!=layer.age || b.slot!=layer.slot || Layers::joined(b))break;
                back[i]=0;
                ++x;
            }
            (d==vlm_space::model?models:spatial)+=x-first;
            float radius=layers.base(d,layer),left=radius;
            // The flat colour fields are continuous. Share their edge
            // positions across changes in feedback age so a sideways view
            // cannot open black slits in a solid fill.
            if(first && d==vlm_space::model && field.ranges[at-1]==d &&
               field.layers[at-1].slot==layer.slot && !Layers::joined(field.layers[at-1])){
                auto& previous=strokes.back();
                left=.5f*(layers.base(d,field.layers[at-1])+radius);
                previous.right=layers.relief.depth(float(first)/width,float(y)/height,left);
                previous.bottomRight=layers.relief.depth(float(first)/width,float(y+1)/height,left);
            }
            auto atCorner=[&](int px,int py,float r){
                return layers.relief.depth(float(px)/width,float(py)/height,r);
            };
            strokes.push_back({float(first),float(y),float(x-first),atCorner(first,y,left),
                atCorner(x,y,radius),atCorner(first,y+1,left),atCorner(x,y+1,radius)});
        }
        sectors.group(strokes,width);
        if(joined)shape(layers);
        objects=sky;
        layers.snapshot(flights);
        coverage=std::clamp(layers.fill,0.f,1.f);
        waves.clear();
        for(auto& wave:layers.waves)wave.snapshot(waves);
        accent=layers.level*(.085f+.28f*layers.accent);
    }

#endif
    // Thin bands of light in front of the picture. Each longitude samples a
    // different part of the spectrum. Use a soft profile across the band.
    void ribbons(const std::array<float,24>& levels,float time){
        for(int side:{-1,1})for(int k=0;k<7;k++){
            Vertex prev[2]{};
            for(int i=0;i<=240;i++){
                float a=(i-120)*float(pi)/120,theta=a+side*.11f*time;
                float band=11.49f*(1-cosf(2*a+.18f*time));
                int j=int(band);
                float l=std::lerp(levels[j],levels[j+1],band-j);
                float pulse=sinf(theta*4+time*.45f+k*.09f);
                float radial=1.94f+.12f*k+.29f*cosf(3*theta+side*.24f*k)+l*.21f;
                float angle=side*(.54f+.14f*sinf(3*theta+side*.42f*k)
                          +.125f*pulse+.076f*cosf(7*theta-.35f*time)+l*.16f+.013f*k);
                float hue=theta*2+.16f*time+side*.9f+k*.13f;
                float intensity=(.17f+.68f*l+.15f*levels[1])*(.73f+.27f*pulse);
                Vertex cur[2];
                for(int edge=0;edge<2;edge++){
                    float lat=angle+(2*edge-1)*(.008f+.008f*l);
                    cur[edge]={radial*sinf(a)*cosf(lat),radial*sinf(lat),-radial*cosf(a)*cosf(lat),
                         0,float(2*edge-1),intensity*(.54f+.46f*sinf(hue)),
                         intensity*(.58f+.42f*cosf(hue)),intensity*(.8f-.2f*sinf(hue))};
                }
                if(i)quad(prev[0],cur[0],cur[1],prev[1]);
                std::copy_n(cur,2,prev);
            }
        }
    }
};
struct Machine {
#ifdef LIGHT_NEON
    NeonSource source;
#else
    vlm_engine::Engine engine;
    vlm_space::Field field;
    Layers layers;
    // Sequence changes start the next effect on a second engine from a dark
    // screen and mix the two pictures, so the old effect fades into the new.
    std::vector<uint8_t> core;
    std::unique_ptr<vlm_engine::Engine> fading;
    std::vector<uint32_t> mixed;
    int fadeTick=0;
    static constexpr int fadeTicks=150;
#endif
    Volume volume;
    std::array<float,24> levels{};
    int selected=-1;
    uint64_t ticks=0;
    explicit Machine(int index){
#ifdef LIGHT_NEON
        (void)index;
        neon::start();
#else
        std::ifstream f("VirtualLightMachine.jag",std::ios::binary);
        if(!f)throw std::runtime_error("Place VirtualLightMachine.jag beside vlmvr");
        std::vector<uint8_t> bytes{std::istreambuf_iterator<char>(f),{}};
        vlm_cart::Info info;std::string why;
        auto e=effects().at(index);
        if(vlm_cart::Build(bytes,&info,&why).empty() || !engine.Start(info.core,e.bank,e.effect,&why))
            throw std::runtime_error(why);
        core=info.core;
        engine.SetWide(64);selected=index;field.history=true;
#endif
    }
    void analyse(const Block& pcm){
        // Log-spaced Goertzel filters with a Hann window and a slower release.
        static const auto window=[]{
            std::array<float,735> w{};
            for(int n=0;n<735;n++)w[n]=(1-cosf(n*2*pi/734))/65536.f;
            return w;
        }();
        float signal[735];
        for(int n=0;n<735;n++)signal[n]=(pcm[2*n]+pcm[2*n+1])*.5f*window[n];
        for(int i=0;i<24;i++){
            float c=2*cosf(2*pi*55*exp2f(i/3.f)/44100);
            float p=0,q=0;
            for(float v:signal){float s=v+c*p-q;q=p;p=s;}
            float power=std::max(0.f,p*p+q*q-c*p*q);
            float target=std::min(1.f,log1pf(sqrtf(power)*(.35f+.12f*i))*.36f);
            levels[i]=std::lerp(levels[i],target,target>levels[i]?.64f:.099f);
        }
    }
    // Mean level of the 24 bands, for the sequencer's beat check.
    float energy()const{float e=0;for(float l:levels)e+=l;return e/24;}
    // Bass level, for the sequencer's beat check.
    float bass()const{return (levels[0]+levels[1]+levels[2]+levels[3])/4;}
    // blend: a sequence change. Blades crossfades its own presets, so only the
    // VLM needs help.
    void advance(const Block& pcm,int index,uint32_t pad,bool blend=false){
#ifdef LIGHT_NEON
        (void)blend;
        analyse(pcm);
        nd3d::Frame frame;
        std::array<float,24> bands{};
        for(int i=0;i<20;i++)bands[i]=levels[(i*23+9)/19];
        int presets=neon::step(frame,index==selected?-1:index,bands.data(),ticks,pad>>20);
        if(presets!=int(effects().size()))throw std::runtime_error("Unexpected Neon preset list");
        if(ticks++)selected=index;
        source.project(frame,levels);
        source.stream->publish(std::move(frame));
#else
        auto effect=effects().at(index);
        std::string why;
        if(index!=selected){
            if(blend){
                fading=std::make_unique<vlm_engine::Engine>(std::move(engine));
                engine=vlm_engine::Engine{};
                if(!engine.Start(core,effect.bank,effect.effect,&why))throw std::runtime_error(why);
                engine.SetWide(64);fadeTick=0;
            }else{
                engine.Select(effect.bank,effect.effect);fading.reset();
            }
            // A blend lets the old light layers decay on their own.
            selected=index;if(!blend)layers={};
        }
        engine.Push(pcm.data(),735);
        engine.SetPad(pad);
        if(pad)engine.SetVlmMode();
        {
            vlm_space::Scope capture(&field,engine.Machine().R32(0xf03f40),width);
            if(!engine.Frame(&why))throw std::runtime_error(why);
        }
        const auto* picture=&engine.Picture();
        if(fading){
            fading->Push(pcm.data(),735);
            if(!fading->Frame(&why))throw std::runtime_error(why);
            // Smoothstep from the outgoing picture to the incoming one.
            float t=float(++fadeTick)/fadeTicks;
            unsigned w=unsigned(256*t*t*(3-2*t));
            const auto& a=fading->Picture();const auto& b=engine.Picture();
            mixed.resize(b.size());
            for(size_t i=0;i<b.size();i++){
                uint32_t x=a[i],y=b[i],out=0;
                for(int shift=0;shift<24;shift+=8){
                    unsigned c=((x>>shift&255)*(256-w)+(y>>shift&255)*w)>>8;
                    out|=c<<shift;
                }
                mixed[i]=out;
            }
            picture=&mixed;
            if(fadeTick>=fadeTicks)fading.reset();
        }
        analyse(pcm);++ticks;
        layers.advance(field,*picture,width,height,levels);
        volume.advance(*picture,width,height,levels,index);
#endif
    }
    void snapshot(Scene& scene)const{
#ifdef LIGHT_NEON
        scene.spatial=source.samples;
        scene.stream=source.stream;
#else
        scene.picture=fading?mixed:engine.Picture();
#endif
        scene.tick=ticks;
        scene.energy=energy();scene.bass=bass();
#ifdef LIGHT_NEON
        source.snapshot(scene.lights);
#else
        volume.snapshot(scene.lights);
#endif
        scene.mesh.clear();
#ifndef LIGHT_NEON
        scene.panorama();
        scene.lift(field,layers);
#endif
        scene.ribbons(levels,float(ticks%2261947)/60);
    }
};
}
