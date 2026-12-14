#pragma once
#include "volume.h"
#include "wave.h"

namespace light {
// A horizontal run with one projection divisor, one effect slot and one
// feedback age. Draw its original pixels once for each half of the panorama.
struct Stroke { float x,y,width,radius,right,bottomLeft,bottomRight; };

// Sort strips by longitude once per audio step. Each eye can skip runs of
// sectors outside its own frustum, even when it sees both mirror images.
struct Sectors {
    static constexpr int count=16,maxRun=10;
    std::array<int,count+1> start{};
    static int index(const Stroke& s,int width){
        return int((s.x+.5f*s.width)*count/width);
    }
    void group(std::vector<Stroke>& strokes,int width){
        start.fill(0);
        for(auto& s:strokes)++start[index(s,width)+1];
        for(int i=1;i<=count;i++)start[i]+=start[i-1];
        auto next=start;
        std::vector<Stroke> sorted(strokes.size());
        for(auto& s:strokes)sorted[next[index(s,width)]++]=s;
        strokes.swap(sorted);
    }
    // Conservative clip half-spaces, in room coordinates. Include the
    // half-texel filter, the widest possible run and the eye translation.
    struct View {
        struct Plane {Vec n;float extra;};
        std::array<Plane,5> planes;
        View(const float* r,const float* e,const float* fov,int width){
            Vec x{r[0],r[1],r[2]},y{r[3],r[4],r[5]},z{r[6],r[7],r[8]};
            float span=Volume::tau*.25f*(1.f/count+float(maxRun+1)/width);
            auto plane=[&](Vec n){
                float offset=n.x*e[0]+n.y*e[1]+n.z*e[2];
                // The stroke shader clamps every corner to at least .5 m.
                return Plane{n,span*std::sqrt(n.x*n.x+n.z*n.z)+std::max(0.f,-2*offset)/.53f};
            };
            planes={plane(x+z*std::tan(fov[0])),plane(x*(-1)-z*std::tan(fov[1])),
                    plane(y*(-1)-z*std::tan(fov[2])),plane(y+z*std::tan(fov[3])),plane(z*(-1))};
        }
        bool visible(int i,int side)const{
            float a=Volume::tau*.5f*((i+.5f)/count-.5f);
            float x=std::sin(a),z=side*std::cos(a);
            // Divide by cos(latitude). Over the image and its tent border
            // cos(latitude) > .53 and abs(tan(latitude)) < 1.58.
            for(auto& [n,extra]:planes)
                if(n.x*x+n.z*z+1.58f*std::abs(n.y)+extra<-.001f)return false;
            return true;
        }
    };
};

struct Layers {
    struct Flight {
        Vec ray,tangent,colour;
        float radius,speed,energy,travel,turn;
        Vec at(float t)const{
            // Continue along the feedback motion, past the listener and out
            // behind. Keep the tangent perpendicular to the source ray.
            float u=std::clamp(t/radius,0.f,1.f);
            Vec p=ray*(radius-t)+tangent*(u*(2-u));
            float angle=turn*std::min(1.f,t/(radius+2.6f));
            float s=std::sin(angle),c=std::cos(angle);
            return {p.x*c-p.y*s,p.x*s+p.y*c,p.z};
        }
    };
    std::vector<Flight> flights;
    std::array<float,6> pulse{};
    float accent=0,level=0;
    int cooldown=0,waveDelay=0;
    float spin=0,fill=0;
    std::vector<Wave> waves;
    static constexpr unsigned history=64;
    std::array<std::array<float,6>,history> pressure{};
    unsigned head=0;

    // A slowly changing depth field for areas filled with feedback.
    // Filter in inverse metres so the smoothing acts on stereo disparity.
    // Sparse marks still carry their individual projection divisors.
    struct Relief {
        static constexpr int cols=38,rows=20;
        struct Sample {float focus=0,weight=0;};
        std::array<Sample,cols*rows> map{};
        float depth(float x,float y,float radius)const{
            float u=std::clamp(x*cols-.5f,0.f,float(cols-1));
            float v=std::clamp(y*rows-.5f,0.f,float(rows-1));
            int i=std::min(cols-2,int(u)),j=std::min(rows-2,int(v));
            auto row=[&](int k){
                auto a=map[k*cols+i],b=map[k*cols+i+1];
                return Sample{a.focus+(u-i)*(b.focus-a.focus),a.weight+(u-i)*(b.weight-a.weight)};
            };
            auto a=row(j),b=row(j+1);
            return 1.f/((1-(a.weight+(v-j)*(b.weight-a.weight)))/radius+a.focus+(v-j)*(b.focus-a.focus));
        }
    } relief;

    void feedback(const vlm_space::Field& field,const std::vector<uint32_t>& image,int w,int h){
        float curl=0;
        int moved=0,lit=0;
        using Map=Relief;
        std::array<Map::Sample,Map::cols*Map::rows> cells{};
        for(int y=1;y<h;y+=3)for(int x=1;x<w;x+=3){
            int i=y*w+x;
            if(!field.ranges[i])continue;
            lit++;
            auto l=field.layers[i];
            float a=x-w*.5f,b=h*.5f-y;
            float r2=900.f+a*a+b*b;
            if(l.dx || l.dy){
                curl+=std::clamp((-a*l.dy-b*l.dx)/r2,-.21f,.21f);
                ++moved;
            }
            auto colour=image[i];
            float value=(.27f*(colour>>16&255)+.55f*(colour>>8&255)+.18f*(colour&255))/255;
            float flow=std::clamp((a*l.dx-b*l.dy)/r2,-.5f,.5f);
            float signal=pressure[(head-std::min<int>(l.age,63))%history][l.slot];
            auto& cell=cells[y*Map::rows/h*Map::cols+x*Map::cols/w];
            // Outward feedback opens a tunnel towards its source. The
            // original luminance, local flow and delayed sound shape its walls.
            float radial=std::min(1.f,(r2-900)/24400);
            float intrinsic=1.f/radius(field.ranges[i],l);
            float focus=.16f+.47f*value+.17f*signal+.24f*radial+.16f*flow+.12f*intrinsic;
            cell.focus+=std::max(.13f,focus*(.58f+.42f*radial));
            cell.weight+=1;
        }
        spin+=.09f*(std::clamp(6*curl/std::max(112,moved),-1.f,1.f)-spin);
        fill+=.14f*(float(lit*9)/(w*h)-fill);
        for(int y=0;y<Map::rows;y++)for(int x=0;x<Map::cols;x++){
            float sum=0,count=0;
            for(int dy=-1;dy<=1;dy++)for(int dx=-1;dx<=1;dx++){
                auto c=cells[std::clamp(y+dy,0,Map::rows-1)*Map::cols+std::clamp(x+dx,0,Map::cols-1)];
                float k=(dy?1:2)*(dx?1:2);
                sum+=c.focus*k;count+=c.weight*k;
            }
            auto& cell=relief.map[y*Map::cols+x];
            float weight=.93f*std::clamp((count-32)/176,0.f,1.f);
            float target=weight*sum/std::max(count,1.f);
            cell.focus+=.17f*(target-cell.focus);
            cell.weight+=.17f*(weight-cell.weight);
        }
    }
    float radius(uint16_t range,vlm_space::Field::Layer layer)const{
        // Keep the original ordering of projected points. For flat marks,
        // split the six effect slots in stereo. The real delay and feedback
        // ages carry each stroke back into the distance without discrete bins.
        float focus=range==vlm_space::model?.49f+.078f*layer.slot:
                    .61f+.59f*132/(132.f+range);
        // Carry the actual attack along the delay line. Older echoes
        // retain their own envelope instead of breathing in lockstep.
        int age=layer.age;
        float signal=pressure[(head-std::min(age,63))%history][layer.slot];
        float near=focus*(1.02f+.53f*signal+.19f*pulse[layer.slot]);
        return std::max(.55f,1.f/(1.f/9+(near-1.f/9)/(1+.13f*age)));
    }
    // Once a mark has travelled through multiple feedback blits it is
    // part of a continuous colour field. Delayed drawings without blit
    // motion keep their own depth, even at an advanced age.
    static bool joined(vlm_space::Field::Layer l){
        return l.age>=2 && (l.dx || l.dy);
    }
    float base(uint16_t range,vlm_space::Field::Layer l)const{
        if(joined(l))return 2.5f;
        float r=radius(range,l);
        if(l.age==1 && (l.dx || l.dy))r=2.f/(1/r+1/2.5f);
        return r;
    }
    void advance(const vlm_space::Field& field,const std::vector<uint32_t>& image,
                 int w,int h,const std::array<float,24>& bands){
        float peak=0,attack=0;
        for(int k=0;k<6;++k){
            auto first=bands.begin()+4*k;
            float signal=*std::max_element(first,first+4);
            attack=std::max(attack,signal-pulse[k]);
            peak=std::max(peak,signal);
            pulse[k]+=.16f*(signal-pulse[k]);
        }
        level=peak;
        accent=std::max(.80f*accent,attack);
        ++head;
        auto& envelope=pressure[head%history];
        auto& prev=pressure[(head-1)%history];
        for(int k=0;k<6;k++)
            envelope[k]=std::lerp(prev[k],std::max(pulse[k],accent),.28f);
        feedback(field,image,w,h);
        for(auto& wave:waves)++wave.age;
        std::erase_if(waves,[](const Wave& v){return v.age>=Wave::life;});
        if(waveDelay)--waveDelay;
        if(!waveDelay && attack>=.105f){
            Wave wave;
            wave.trace(field,image,w,h,[&](int at){
                return relief.depth((at%w+.5f)/w,(at/w+.5f)/h,base(field.ranges[at],field.layers[at]));
            },attack,spin,fill);
            if(!wave.edges.empty())waves.push_back(std::move(wave));
            waveDelay=Wave::interval;
        }
        for(auto& p:flights)p.travel+=p.speed;
        std::erase_if(flights,[](auto& p){return p.travel>p.radius+2.6f;});
        if(cooldown>0){--cooldown;return;}
        if(attack<.09f)return;
        cooldown=6;
        // A transient frees a cross-section of the strokes. Prefer
        // first-generation feedback, which carries the actual blit's vector.
        // Angular cells bound the cost even for full-screen Delta effects.
        constexpr int cols=16,rows=9;
        int picks[cols*rows]{},scores[cols*rows]{};
        for(int i=0;i<w*h;i++){
            if(!field.ranges[i])continue;
            auto c=image[i];
            int power=std::max({c>>16&255,c>>8&255,c&255});
            if(power<32)continue;
            int cell=i%w*cols/w+i/w*rows/h*cols;
            auto age=field.layers[i].age;
            int score=power+(age==1?128:age==0?96:std::max(0,56-int(age)*4));
            if(score>scores[cell]){scores[cell]=score;picks[cell]=i;}
        }
        for(int cell=0;cell<cols*rows;cell++){
            if(!scores[cell])continue;
            int i=picks[cell];
            auto tag=field.layers[i];
            float a=((i%w+.5f)/w-.5f)*Volume::tau*.5f,b=(.5f-(i/w+.5f)/h)*2;
            Vec d=Volume::direction(a,b),right={cosf(a),0,sinf(a)};
            Vec up=Volume::direction(a,b+Volume::tau*.25f);
            Vec motion=right*(tag.dx*cosf(b))-up*float(tag.dy);
            if(motion.length()<.01f){
                // A purely radial exit folds the entire ring back onto a
                // single spot behind the head. Split stationary generators
                // into oblique paths and keep the turn fixed at emission.
                float turn=(tag.slot&1?-.55f:.55f)+.20f*spin;
                motion=right*(a-b*turn)+up*(b+a*turn);
            }
            if(motion.length()<.001f)motion=right;
            float clearance=.60f+.32f*std::min(1.f,float(tag.age)/14);
            Vec tangent=motion*(clearance/motion.length());
            auto c=image[i];
            Vec rgb{float(c>>16&255),float(c>>8&255),float(c&255)};
            float r=relief.depth((i%w+.5f)/w,(i/w+.5f)/h,base(field.ranges[i],tag));
            float speed=(.98f+1.32f*attack+.22f*std::max(0.f,r-1))/60;
            float gain=(.44f+.80f*attack)/(1+1.5f*fill);
            flights.push_back({d,tangent,rgb*(1.f/255),r,speed,gain,0,spin});
        }
    }
    void snapshot(std::vector<Light>& out)const{
        out.clear();
        for(auto& p:flights){
            float t=p.travel;
            float fade=std::min({1.f,t*4,(p.radius+2.6f-t)*1.4f});
            // Let the original rear pattern show through as successive
            // fronts overlap on the far side of the listener.
            float pass=std::clamp((t-p.radius+.18f)/.98f,0.f,1.f);
            fade*=1-.68f*pass*pass*(3-2*pass);
            out.push_back({p.at(t),.043f,p.at(t-p.speed),0,p.at(t-2*p.speed),0,
                           p.colour,fade*p.energy});
        }
    }
};
}
