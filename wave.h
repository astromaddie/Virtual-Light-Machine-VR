#pragma once
#include "volume.h"
#include "vlm_space.h"

namespace light {
// One edge of a contour on an attack. Adjacent edges share both their
// starting positions and paths, including across generator boundaries.
struct Wave {
    static constexpr int life=106,interval=18,limit=1024;
    struct Edge { Vec a,b,colour; };
    struct Span {
        Vec a,b,previousA,previousB,tailA,tailB,oldTailA,oldTailB,colour;
        float energy;
    };
    std::vector<Edge> edges;
    float turn=0,energy=0;
    int age=0;

    // All points on a wave use the same clock, with a different starting
    // distance for each point. The middle opens into a passage as it arrives.
    struct Step {
        float t,s,c;
        Step(float tick,float turn){
            t=std::clamp(tick/life,0.f,1.f);
            float angle=turn*t*(2-t);
            s=std::sin(angle);c=std::cos(angle);
        }
        Vec at(Vec p)const{
            float r=std::sqrt(p.x*p.x+p.y*p.y);
            // Let the pattern approach from straight ahead. Open the
            // centre only as the surface comes within a metre of the user.
            float z=std::lerp(p.z,2.25f,t);
            float u=std::clamp((z+1.12f)/1.12f,0.f,1.f);
            float open=u*u*(3-2*u);
            float k=(1-open)+open*(.59f/std::max(.04f,r)+1.05f/(1+.48f*r));
            return {(c*p.x-s*p.y)*k,(s*p.x+c*p.y)*k,z};
        }
    };
    void snapshot(std::vector<Span>& out)const{
        Step now(age,turn),before(age-2,turn),tail(age-6,turn),oldTail(age-8,turn);
        float gain=energy*std::clamp(std::min(age/9.f,(life-age)/21.f),0.f,1.f);
        for(auto& e:edges)
            out.push_back({now.at(e.a),now.at(e.b),before.at(e.a),before.at(e.b),
                           tail.at(e.a),tail.at(e.b),oldTail.at(e.a),oldTail.at(e.b),e.colour,gain});
    }

    // Use the same crossing for both sides of each grid edge. This preserves
    // loops and forks without drawing a rectangular copy of the picture.
    struct Cell {
        Vec colour{};
        float value=0,distance=0;
    };
    template<class Depth>
    void trace(const vlm_space::Field& field,const std::vector<uint32_t>& picture,
               int w,int h,Depth depth,float attack,float spin,float fill){
        turn=spin;
        energy=.48f+.54f*attack;
        for(int step:{4,6,10,16}){
            if(step==4 && fill>.35f)continue;
            int nx=(w+step-1)/step,ny=(h+step-1)/step;
            std::vector<Cell> grid(nx*ny);
            float peak=0,total=0;
            for(int y=0;y<ny;y++)for(int x=0;x<nx;x++){
                Cell& v=grid[y*nx+x];
                float sum=0,best=0;
                for(int j=y*step;j<std::min(h,(y+1)*step);j++)
                    for(int i=x*step;i<std::min(w,(x+1)*step);i++){
                        int at=j*w+i;
                        auto pixel=picture[at];
                        if(!field.ranges[at] || !pixel)continue;
                        Vec rgb{float(pixel>>16&255),float(pixel>>8&255),float(pixel&255)};
                        // Use chroma as well as brightness. Dense feedback
                        // can have a nearly constant peak channel.
                        float level=(.29f*rgb.x+.53f*rgb.y+.18f*rgb.z)*.65f+
                                    .35f*std::max({rgb.x,rgb.y,rgb.z});
                        sum+=level;
                        if(level<=best)continue;
                        best=level;
                        v.colour=rgb*(1.f/255);
                        v.distance=depth(at);
                    }
                v.value=.55f*best+.45f*sum/(step*step);
            }
            // A single source point already has a particle path. Smooth
            // the field before tracing so isolated pixels do not turn into
            // little diamonds. Filter colour and depth only over lit cells.
            auto raw=grid;
            for(int y=0;y<ny;y++)for(int x=0;x<nx;x++){
                float sum=0,distance=0;
                Vec colour{};
                for(int dy=-1;dy<=1;dy++)for(int dx=-1;dx<=1;dx++){
                    auto& v=raw[std::clamp(y+dy,0,ny-1)*nx+std::clamp(x+dx,0,nx-1)];
                    float k=(dy?1:2)*(dx?1:2)*v.value;
                    sum+=k;distance+=k*v.distance;colour=colour+v.colour*k;
                }
                if(sum>0){
                    auto& v=grid[y*nx+x];
                    v={colour*(1/sum),sum/16,distance/sum};
                    peak=std::max(peak,v.value);total+=v.value;
                }
            }
            if(peak<24)return;
            float iso=.39f*peak+.61f*total/(nx*ny);
            edges.clear();
            auto at=[&](int x,int y){return grid[y*nx+x];};
            auto crossing=[&](int x,int y,int dx,int dy){
                auto p=at(x,y),q=at(x+dx,y+dy);
                float t=(iso-p.value)/(q.value-p.value);
                float a=((x+.5f+dx*t)*step/w-.5f)*Volume::tau*.5f;
                float b=(.5f-(y+.5f+dy*t)*step/h)*2;
                float d=!p.distance?q.distance:!q.distance?p.distance:std::lerp(p.distance,q.distance,t);
                return Volume::direction(a,b)*d;
            };
            for(int y=0;y<ny-1 && edges.size()<=limit;y++)for(int x=0;x<nx-1;x++){
                Cell a=at(x,y),b=at(x+1,y),c=at(x+1,y+1),d=at(x,y+1);
                bool h0=a.value>=iso,h1=b.value>=iso,h2=c.value>=iso,h3=d.value>=iso;
                if(h0==h1 && h1==h2 && h2==h3)continue;
                Vec p[4];int n=0;
                if(h0!=h1)p[n++]=crossing(x,y,1,0);
                if(h1!=h2)p[n++]=crossing(x+1,y,0,1);
                if(h2!=h3)p[n++]=crossing(x,y+1,1,0);
                if(h3!=h0)p[n++]=crossing(x,y,0,1);
                if(n==4 && ((a.value+b.value+c.value+d.value)*.25f>=iso)!=h0)
                    std::swap(p[1],p[3]);
                auto bright=[](Cell a,Cell b){return a.value>b.value?a:b;};
                Vec colour=bright(bright(a,b),bright(c,d)).colour;
                for(int i=0;i<n;i+=2){
                    // Avoid stretching an edge across the eye or joining
                    // unrelated layers a long way apart in depth.
                    auto u=p[i],v=p[i+1];
                    if((u-v).length()>.64f || (u-v).length()<.0001f)continue;
                    float r=std::hypot(u.x+v.x,u.y+v.y);
                    if(r<.13f)continue;
                    edges.push_back({u,v,colour*std::min(1.f,(r-.13f)*5)});
                }
            }
            if(edges.size()<=limit)return;
        }
    }
};
}
