#pragma once
#include <mutex>
#include "nd3d.h"
namespace neon {
void start();
int step(nd3d::Frame&,int,const float*,uint32_t,uint16_t);
}
namespace light {
inline const std::array<int,100>& effects(){
    static auto list=[]{
        std::array<int,100> a{};
        for(int i=0;i<100;i++)a[i]=i;
        return a;
    }();
    return list;
}
inline std::string effect_name(int n){return "Preset "+std::to_string(n+1)+" / 100";}

// Scene snapshots can be superseded. The command stream cannot, as textures
// created or resolved in an earlier tick can be sampled by every later tick.
struct NeonStream {
    std::mutex mutex;
    std::deque<nd3d::Frame> pending;
    void publish(nd3d::Frame&& f){
        std::lock_guard lock(mutex);
        pending.emplace_back(std::move(f));
    }
    std::deque<nd3d::Frame> consume(uint64_t tick){
        std::lock_guard lock(mutex);
        std::deque<nd3d::Frame> ready;
        while(!pending.empty() && pending.front().number<tick){
            ready.emplace_back(std::move(pending.front()));
            pending.pop_front();
        }
        return ready;
    }
};
struct NeonSource {
    std::shared_ptr<NeonStream> stream=std::make_shared<NeonStream>();
    struct Flight {Vec from,side,tint;float power;int age;};
    std::vector<Flight> lights;
    int samples=0;
    // A moving cross-section of actual GX geometry. Follow design rays
    // inward and bend past the shoulder rather than through the eye point.
    void project(const nd3d::Frame& frame,const std::array<float,24>& levels){
        for(auto& f:lights)++f.age;
        std::erase_if(lights,[](auto& f){return f.age>=108;});
        std::array<Flight,32> strip{};
        float envelope=0;
        for(float l:levels)envelope+=l/24;
        samples=0;
        unsigned seed=frame.number*1664525u+1013904223u;
        for(auto& draw:frame.cmds){
            if(draw.op!=nd3d::Op::kDraw || draw.b<=6)continue;
            auto& d=frame.states[draw.c];
            for(unsigned j=0;j<draw.b;j+=std::max(1u,draw.b/900)){
                auto& p=frame.vertices[draw.a+j];
                auto dot=[&](int i){auto v=d.vs[i];return v[0]*p.x+v[1]*p.y+v[2]*p.z+v[3];};
                float z=dot(3);
                if(!(z>0))continue;
                float u=(1+dot(0)/z)*.5f,v=(1-dot(1)/z)*.5f;
                if(!(u>=0 && u<1 && v>=0 && v<1))continue;
                unsigned argb=p.argb;
                float a=(argb>>24)/255.f;
                if(!(argb&0xffffff) || !a)continue;
                // Reservoir sampling keeps sparse and dense GX batches at
                // the same cost, without biasing toward the last pass.
                seed=seed*1664525u+1013904223u;
                unsigned slot=++samples<=32?samples-1:(uint64_t(seed)*samples>>32);
                if(slot>=strip.size())continue;
                float lon=(u-.5f)*3.141593f,lat=1-2*v;
                float radius=std::clamp(z*.00145f,.96f,3.4f);
                Vec ray{sinf(lon)*cosf(lat),sinf(lat),-cosf(lon)*cosf(lat)};
                Vec right{cosf(lon),0,sinf(lon)},up{-sinf(lon)*sinf(lat),cosf(lat),cosf(lon)*sinf(lat)};
                float angle=slot*2.399963f+frame.number*.031f;
                Vec tangent=right*cosf(angle)+up*sinf(angle);
                Vec rgb{float(argb>>16&255),float(argb>>8&255),float(argb&255)};
                float drive=.55f*levels[std::min(23,int(24*u))]+envelope;
                strip[slot]={ray*radius,tangent*(.53f+.29f*v),rgb*(1.f/255),a*std::min(.54f,drive*.58f),0};
            }
        }
        for(auto& f:strip)if(f.power>.008f)lights.push_back(f);
    }
    void snapshot(std::vector<Light>& out)const{
        out.clear();out.reserve(lights.size());
        for(auto& f:lights){
            auto at=[&](int age){
                float t=std::max(0,age)/107.f;
                return f.from*(1-2*t)+f.side*sinf(t*3.141593f);
            };
            float t=f.age/107.f;
            float energy=std::min(1.f,t*8)*(1-t*t);
            out.push_back({at(f.age),.012f,at(f.age-1),0,at(f.age-2),t,f.tint,energy*f.power});
        }
    }
};
}
