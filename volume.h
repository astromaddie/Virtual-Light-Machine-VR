#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <vector>

namespace light {
// Sample the same short motion history at each display time. A new block
// changes the origin of the history, not the position of the playback clock.
struct LightClock {
    double shown=0;
    float step(uint64_t tick,double elapsed,bool advancing){
        if(!tick)return 0;
        if(!shown || tick>shown+4 || tick<shown)shown=std::max(1.,double(tick)-1);
        else if(advancing)shown+=elapsed*60;
        shown=std::clamp(shown,double(tick)-2,double(tick));
        return float(shown-tick+2);
    }
};

struct Vec {
    float x,y,z;
    Vec operator+(Vec b)const{return {x+b.x,y+b.y,z+b.z};}
    Vec operator-(Vec b)const{return {x-b.x,y-b.y,z-b.z};}
    Vec operator*(float k)const{return {k*x,k*y,k*z};}
    float length()const{return sqrtf(x*x+y*y+z*z);}
};
inline Vec mix(Vec a,Vec b,float t){return a+(b-a)*t;}

// A luminous volume in world space, with the two previous audio positions.
// radius is the transverse extent in metres. The shader integrates a stretched
// Gaussian along the sightline for trails, a round one for loose particles.
struct Light {
    Vec now;float radius;
    Vec last;float point;
    Vec older;float age;
    Vec tint;float strength;
};
static_assert(sizeof(Light)==16*sizeof(float));

struct Volume {
    static constexpr int paths=18,strands=3,memory=96,life=210,births=8;
    static constexpr int limit=paths*strands*memory+births*life;
    static constexpr float tau=6.28318530718f;
    struct Sample {Vec pos,colour;float power;};
    struct Path {
        std::array<std::array<Sample,memory>,strands> history{};
        float phase=0,beat=0,twist=0;
        Vec colour{};
    };
    struct Spark {
        Vec now,last,older,tint,axis;
        float angle,turn,distance,drift,size,energy;
        int remaining=0;
    };
    struct Seed {int x,y;Vec colour;float peak;};
    std::array<Path,paths> streams{};
    std::array<Spark,births*life> dust{};
    uint32_t random=0xb131u;
    uint64_t ticks=0;
    int head=0;
    float bass=0,treble=0,shape=0;
    float unit(){
        random^=random<<13;random^=random>>17;random^=random<<5;
        return float(random>>8)*(1.f/16777216);
    }
    static float wrap(float a){return a>=tau?a-tau:a<0?a+tau:a;}
    static Vec direction(float lon,float lat){
        return {sinf(lon)*cosf(lat),sinf(lat),-cosf(lon)*cosf(lat)};
    }
    // Search a bounded set of samples from the actual feedback buffer. Keep
    // coloured highlights in preference to clipped white hot spots.
    Seed seed(const std::vector<uint32_t>& image,int w,int h,int sector){
        Seed best{};float score=-1;
        for(int n=0;n<48;n++){
            int x=int((sector+unit())*w/paths),y=int(unit()*h);
            x=std::min(x,w-1);
            uint32_t pixel=image[y*w+x];
            Vec c{float(pixel>>16&255),float(pixel>>8&255),float(pixel&255)};
            float peak=std::max({c.x,c.y,c.z}),floor=std::min({c.x,c.y,c.z});
            float s=peak-.56f*floor;
            if(s>score){best={x,y,c*(1.f/std::max(24.f,peak)),peak/255.f};score=s;}
        }
        return best;
    }
    void emit(Spark& p,const Seed& s,int w,int h,int i,float energy){
        // Half the lights emerge at the original VLM longitude and elevation.
        // The others extend the field over the poles and around the back.
        float lon=(s.x/float(w)-.5f)*tau*.5f,lat=(.5f-s.y/float(h))*2;
        if(i&1){lon=unit()*tau;lat=asinf(2*unit()-1);}
        else if(i&2)lon=tau*.5f-lon;
        p.angle=lon;p.axis={lat,unit()*tau,.11f+.17f*unit()};
        p.turn=(unit()<.5f?-1:1)*(.12f+unit()*.20f+.09f*energy);
        p.distance=.47f+1.92f*unit();p.drift=unit()*tau;
        p.size=.006f+.020f*unit();p.energy=(.38f+.62f*unit())*(.63f+.6f*energy);
        p.tint=s.colour;p.remaining=life;
    }
    void advance(const std::vector<uint32_t>& image,int w,int h,const std::array<float,24>& levels,int preset){
        bass+=.12f*((levels[0]+levels[1]+levels[2])/3-bass);
        treble+=.14f*(*std::max_element(levels.begin()+12,levels.end())-treble);
        shape+=.02f*((preset%7)/6.f-shape);
        std::array<Seed,paths> seeds;
        Seed brightest{};
        for(int i=0;i<paths;i++){
            seeds[i]=seed(image,w,h,i);
            if(seeds[i].peak>brightest.peak)brightest=seeds[i];
        }
        head=(head+1)%memory;
        for(int i=0;i<paths;i++){
            auto& p=streams[i];
            auto s=seeds[i].peak>.12f?seeds[i]:brightest;
            if(s.peak>.03f)p.colour=mix(p.colour,s.colour,ticks?.085f:1.f);
            float band=levels[(7*i)%24];
            p.beat+=.23f*(band-p.beat);
            // Integrate velocity, never multiply the absolute clock by a
            // changing level. The orbit continues smoothly across track cuts.
            p.phase=wrap(p.phase+(.28f+.035f*(i%5)+.16f*bass+.14f*p.beat)/60);
            p.twist=wrap(p.twist+(3.05f+.35f*(i%6)+1.2f*treble)/60);
            float lane=i*2.39996323f;
            float a=p.phase+lane;
            float lon=lane+(i%2?1:-1)*p.phase+.18f*sinf(2*a+.3f*i);
            float lat=(.40f+.22f*(i%5))*sinf(a*2+i*.63f)+(.12f+.14f*shape)*sinf(3*a);
            float d=.5f+.5f*cosf(a*2+i*.3f);
            float radius=.53f+1.55f*d*d;
            Vec normal=direction(lon,lat),right{cosf(lon),0,sinf(lon)};
            Vec up=direction(lon,lat+tau*.25f);
            for(int j=0;j<strands;j++){
                float spin=p.twist+lane+j*tau/strands;
                float curl=(.074f+.050f*shape+.028f*treble)*(j?1:.52f);
                Vec offset=right*cosf(spin)+up*sinf(spin)+normal*(.65f*sinf(spin+a));
                Vec pos=(normal+offset*curl)*radius;
                Vec tint=j?mix(p.colour,streams[(i+paths-1)%paths].colour,.32f):p.colour;
                p.history[j][head]={pos,tint,.38f+.54f*p.beat+.34f*bass+.22f*treble};
            }
        }
        for(int i=0;i<births;i++){
            auto s=seeds[int(unit()*paths)];
            if(s.peak<.1f)s=brightest;
            auto& p=dust[(ticks%life)*births+i];
            if(s.peak>.03f)emit(p,s,w,h,i,levels[3*i]);
        }
        for(auto& p:dust)if(p.remaining){
            p.angle=wrap(p.angle+p.turn*(1+.28f*bass)/60);
            p.drift=wrap(p.drift+(.52f+.15f*bass)/60);
            float r=.46f+(p.distance-.46f)*(.5f+.5f*cosf(p.drift));
            float lat=p.axis.x+p.axis.z*sinf(p.drift+p.axis.y);
            p.older=p.last;p.last=p.now;p.now=direction(p.angle,lat)*r;
            if(p.remaining==life)p.older=p.last=p.now;
            --p.remaining;
        }
        ++ticks;
    }
    void snapshot(std::vector<Light>& out)const{
        out.clear();out.reserve(limit);
        int n=int(std::min<uint64_t>(ticks,memory));
        for(const auto& p:streams)for(int j=0;j<strands;j++){
            auto& trail=p.history[j];
            for(int i=0;i<n;i++){
                int k=(head+memory-i)%memory;
                auto& a=trail[k];
                auto& b=trail[i+1<n?(k+memory-1)%memory:k];
                auto& c=trail[i+2<n?(k+memory-2)%memory:i+1<n?(k+memory-1)%memory:k];
                float age=i/float(memory-1);
                // Dissolve the tail into a progressively wider cloud. Clamp
                // the very first partial history to avoid a startup streak.
                float envelope=(1-age)*(1-age*age)*std::min(1.f,(n-i)/10.f);
                float size=(.53f*a.pos.length()+.47f)*(j?.015f:.029f)*(1+.84f*age+.42f*a.power);
                out.push_back({a.pos,size,b.pos,0,c.pos,age,a.colour,
                               envelope*a.power*(j?.70f:1.02f)});
            }
        }
        for(const auto& p:dust)if(p.remaining){
            float t=p.remaining/float(life);
            float fade=std::min({1.f,(1-t)*9,t*4});
            out.push_back({p.now,p.size,p.last,1,p.older,t,p.tint,fade*p.energy*(.80f+.55f*treble)});
        }
    }
};
}
