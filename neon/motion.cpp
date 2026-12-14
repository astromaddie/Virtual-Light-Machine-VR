// Offline regression for Blades preset 12 (zero-based index 11).
// The two passes move together under the original idle controller script.
// Inspect GX before rendering so a 30-second check needs no XR session.
#include "../player.h"

using namespace light;
// Perturb the predicted timestamp by less than a millisecond. At 120 Hz
// every scene should hold for two frames. Other rates use adjacent lengths.
static bool cadence(int hz){
    NeonClock clock;
    double previous=0;
    int count=0,last=0;
    for(int i=1;i<=20*hz;i++){
        double now=double(i)/hz+.00028*sin(i*.535);
        int ticks=clock.advance(now-previous,true);
        previous=now;
        if(!ticks)continue;
        if(ticks!=1 || i-last<hz/60 || i-last>(hz+59)/60)return false;
        last=i;++count;
    }
    return count==1200 && !clock.advance(.1,false) && clock.advance(.05,true)==3;
}

int main(int argc,char** argv){
    // --spin checks Blades' own rotation; otherwise check it can be held still.
    bool spin=argc>1 && std::string(argv[1])=="--spin";
    if(!spin)setenv("NEON_STILL","1",1);
    for(int hz:{72,80,90,120,144})if(!cadence(hz)){
        std::cerr<<"Uneven Neon cadence at "<<hz<<" Hz\n";
        return 1;
    }
    constexpr int preset=11;
    auto machine=std::make_unique<Machine>(preset);
    Music music;
    Block pcm{};
    float camera=0,feedback=0,low=1e9f,high=-1e9f;
    int geometryFrames=0,warpFrames=0;
    for(int i=0;i<1800;i++){
        music.render(pcm);
        machine->advance(pcm,preset,0);
        auto frames=machine->source.stream->consume(machine->ticks);
        if(frames.size()!=1 || frames.front().number!=unsigned(i))return 1;
        if(i<60)continue; // Let the initial crossfade finish.
        auto& frame=frames.front();
        for(auto& cmd:frame.cmds){
            if(cmd.op!=nd3d::Op::kDraw)continue;
            auto& d=frame.states[cmd.c];
            if(d.pixel_shader==7 && cmd.b==6){
                feedback=std::max(feedback,fabsf(atan2f(d.vs[5][0],d.vs[4][0])));
                ++warpFrames;
            }
            if(d.pixel_shader==0 && cmd.b==2400){
                // This geometry faces -Z in the preset's resting view.
                camera=std::max(camera,acosf(std::clamp(-d.vs[3][2],-1.f,1.f)));
                float x=frame.vertices[cmd.a].x;
                low=std::min(low,x);high=std::max(high,x);
                ++geometryFrames;
            }
        }
    }
    std::cout<<"camera "<<camera*180/pi<<" deg, feedback "<<feedback*180/pi
             <<" deg, vertex travel "<<high-low<<", passes "<<geometryFrames<<"/"<<warpFrames<<"\n";
    if(geometryFrames!=1740 || warpFrames!=1740 || high-low<1)return 1;
    if(spin)return std::max(camera,feedback)<10*pi/180;
    return camera>.05f || feedback>.05f;
}
