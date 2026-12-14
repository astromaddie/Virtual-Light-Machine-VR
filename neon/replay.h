#pragma once
#include <cstdlib>
#include <cstring>
#include <string>
#include <unordered_map>
#include "nd3d.h"
#include "../volume_gl.h"
#include "relief.h"

namespace light {
// Replay GX in its own framebuffer. A resolve freezes a layer for later draws,
// including draws in subsequent ticks. UV (0,0) is the top left in guest space.
struct NeonGL {
    NeonRelief relief;
    struct Image { GLuint id=0,layers[2]{}; unsigned w=0,h=0,tick=0; };
    std::unordered_map<unsigned,Image> images;
    struct Resolve { unsigned surface=0,texture=0,tick=0; } pending;
    unsigned feedbackW=0,feedbackH=0;
    struct Program {
        GLuint id;
        GLint vs,ps,fill,passKind,previous;
    } effect[27],present,crossfade,output;
    GLuint vao,vbo,fbo,samplers[18],history[2];
    static void discard(Image& t){
        glDeleteTextures(1,&t.id);
        glDeleteTextures(2,t.layers);
    }
    Image& image(unsigned key,unsigned w,unsigned h,const void* data=nullptr){
        auto& t=images[key];
        if(!data && t.layers[0] && t.w==w && t.h==h)return t;
        if(!t.id)glGenTextures(1,&t.id);
        glActiveTexture(GL_TEXTURE10);glBindTexture(GL_TEXTURE_2D,t.id);
        if(t.w!=w || t.h!=h){
            glDeleteTextures(2,t.layers);t.layers[0]=t.layers[1]=0;
            t.w=w;t.h=h;
            glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR);
            glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
            glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_MIRRORED_REPEAT);
            glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
            glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA8,w,h,0,GL_RGBA,GL_UNSIGNED_BYTE,data);
        }else if(data)glTexSubImage2D(GL_TEXTURE_2D,0,0,0,w,h,GL_RGBA,GL_UNSIGNED_BYTE,data);
        if(!data && !t.layers[0]){
            // Keep the guest colour intact for feedback. Two additional RGB
            // buffers carry the near and middle portions of this exact light.
            glGenTextures(2,t.layers);
            for(auto layer:t.layers){
                glBindTexture(GL_TEXTURE_2D,layer);
                glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR);
                glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
                glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_MIRRORED_REPEAT);
                glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
                glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA8,w,h,0,GL_RGBA,GL_UNSIGNED_BYTE,nullptr);
            }
            glBindTexture(GL_TEXTURE_2D,t.id);
        }
        return t;
    }
    // A switch over every effect makes even a mask sprite pay for the
    // seven-tap blurs' register footprint. Fix the effect at link time.
    static Program compile(int variant,bool finalMix=false){
        GLuint program=glCreateProgram();
        shader(program,GL_VERTEX_SHADER,R"(#version 330 core
            layout(location=0) in vec3 pos;
            layout(location=1) in vec4 bgra;
            layout(location=2) in vec4 uv;
            uniform vec4 v[8];
            uniform float fill;
            out vec2 tc0,tc1;
            out vec4 tint;
            void main(){
                vec4 p=vec4(pos,1),a=vec4(uv.xy,0,1),b=vec4(uv.zw,0,1);
                float w=dot(v[3],p);
                gl_Position=vec4(dot(v[0],p)*fill,-dot(v[1],p)*fill,2.*dot(v[2],p)-w,w);
                tint=bgra.bgra;
                tc0=vec2(dot(v[4],a),dot(v[5],a));
                tc1=vec2(dot(v[6],b),dot(v[7],b));
            })");
        std::string source="#version 330 core\n";
        if(variant<0)source+="uniform int shader;\n";
        else source+="const int shader="+std::to_string(variant)+";\n";
        // The feedback passes never need to load the final share history.
        source+=finalMix?"const int kind=2;\n":"uniform bool mixer;\n#define kind int(mixer)\n";
        source+=R"(
            in vec2 tc0,tc1;
            in vec4 tint;
            uniform vec4 c[5];
            uniform sampler2D s0,s1,s2;
            uniform sampler2D n0,n1,n2,m0,m1,m2;
            uniform sampler2D lastShare;
            layout(location=3) out vec2 share;
            uniform vec3 previous;
            layout(location=0) out vec4 pixel;
            layout(location=1) out vec4 foreground;
            layout(location=2) out vec4 middle;
            vec3 total=vec3(0.),front=vec3(0.),body=vec3(0.);
            // The guest alpha stays on s0..2. Only the two extra light
            // buffers carry a first moment of depth, weighted by RGB energy.
            vec2 moment=vec2(0.);
            float energy(vec3 c){return dot(c,vec3(1./3.));}
            vec4 tap(sampler2D s,sampler2D n,sampler2D m,vec2 uv,float weight,float age){
                vec4 c=texture(s,uv);
                if(kind!=0){
                    // Follow every UV warp in the original pixel program. Only
                    // an actual previous-frame echo moves back in the volume.
                    vec4 a=texture(n,uv)*weight,b=texture(m,uv)*weight;
                    total+=c.rgb*weight;
                    front+=a.rgb*(1.-.095*age);
                    body+=b.rgb*(1.-.058*age)+a.rgb*(.095*age);
                    // Each old echo recedes inside its range before it
                    // spills into the next one. Current-tick resolves don't.
                    moment+=vec2(a.a*(1.-.15*age),
                                 b.a*(1.-.10*age)+energy(a.rgb)*(.095*age));
                }
                return c;
            }
            vec4 T0(vec2 p){return tap(s0,n0,m0,p,shader==2?1.-tint.z:1.,previous.x);}
            vec4 T1(vec2 p){
                // Displacements, gains and channel selectors do not emit light.
                if(shader==4 || shader==5 || shader==7 || shader==9 ||
                   (shader>=12 && shader<=18) || shader==23 || shader==24)
                    return texture(s1,p);
                return tap(s1,n1,m1,p,shader==2?tint.z:1.,previous.y);
            }
            vec4 T2(vec2 p){
                if(shader==21 || shader==24 || shader==25)return texture(s2,p);
                return tap(s2,n2,m2,p,1.,previous.z);
            }
            )"
#include "neon_ps.inc"
            R"(
            void main(){
                pixel=colour();
                vec3 light=clamp(pixel.rgb,0.,1.);
                vec2 focus;
                if(kind==0){
                    // Split before additive blending, per fragment, using the
                    // perspective W of the source geometry, never a mixer quad.
                    float w=1./gl_FragCoord.w;
                    float f=1.-smoothstep(680.,1100.,w);
                    focus=1.-smoothstep(vec2(190.,780.),vec2(1080.,3400.),vec2(w));
                    front=light*f;
                    body=light*(1.-f)*(1.-smoothstep(1800.,3400.,w));
                }else{
                    // Linear mixes are exact. For nonlinear effects attribute
                    // the output to the input energy, conserving each channel.
                    // Normalise before any nonlinear colour remapping.
                    focus=clamp(moment/max(vec2(.002),vec2(energy(front),energy(body))),0.,1.);
                    vec3 ratio=light/max(total,vec3(.0001));
                    front=min(light,front*ratio);
                    body=min(light-front,body*ratio);
                }
                if(kind==2){
                    // Smooth only the final depth assignment at 60 Hz. Transfer
                    // surplus light to the deficient shells in its own colour.
                    // Never put yesterday's RGB in the display or feedback.
                    vec3 farLight=max(vec3(0.),light-front-body);
                    vec3 one=vec3(1.);
                    vec3 raw=vec3(dot(front,one),dot(body,one),dot(farLight,one));
                    float sum=dot(raw,one);
                    raw/=max(sum,.0001);
                    vec2 old=texelFetch(lastShare,ivec2(gl_FragCoord.xy),0).rg;
                    share=mix(old,raw.xy,.20*smoothstep(.0,.12,sum));
                    vec3 desired=vec3(share,max(0.,1.-share.x-share.y));
                    desired/=dot(desired,one);
                    vec3 deficit=max(vec3(0.),desired-raw);
                    vec3 keep=min(one,desired/max(raw,vec3(.0001)));
                    front*=keep.x;
                    body*=keep.y;
                    vec3 surplus=max(vec3(0.),light-front-body-farLight*keep.z);
                    surplus/=max(.0001,dot(deficit,one));
                    front+=surplus*deficit.x;
                    body+=surplus*deficit.y;
                    pixel.rgb=max(vec3(0.),light-front-body);
                }
                foreground=vec4(front,energy(front)*focus.x);
                middle=vec4(body,energy(body)*focus.y);
            })";
        shader(program,GL_FRAGMENT_SHADER,source.c_str());
        glLinkProgram(program);
        GLint ok;glGetProgramiv(program,GL_LINK_STATUS,&ok);
        if(!ok)throw std::runtime_error("Neon shader link failed");
        glUseProgram(program);
        auto loc=[&](const char* n){return glGetUniformLocation(program,n);};
        glUniform1i(loc("s0"),0);glUniform1i(loc("s1"),1);glUniform1i(loc("s2"),2);
        glUniform1i(loc("n0"),3);glUniform1i(loc("n1"),4);glUniform1i(loc("n2"),5);
        glUniform1i(loc("m0"),6);glUniform1i(loc("m1"),7);glUniform1i(loc("m2"),8);
        glUniform1i(loc("lastShare"),9);
        return {program,loc("v"),loc("c"),loc("fill"),loc("mixer"),loc("previous")};
    }
    NeonGL(){
        for(int i=0;i<27;i++)effect[i]=compile(i);
        present=compile(26,true);crossfade=compile(2,true);output=compile(-1,true);
        glGenVertexArrays(1,&vao);glBindVertexArray(vao);
        glGenBuffers(1,&vbo);glBindBuffer(GL_ARRAY_BUFFER,vbo);
        for(int i=0;i<3;i++)glEnableVertexAttribArray(i);
        glVertexAttribPointer(0,3,GL_FLOAT,GL_FALSE,32,nullptr);
        glVertexAttribPointer(1,4,GL_UNSIGNED_BYTE,GL_TRUE,32,(void*)12);
        glVertexAttribPointer(2,4,GL_FLOAT,GL_FALSE,32,(void*)16);
        glGenSamplers(18,samplers);
        int wrap[]={GL_REPEAT,GL_MIRRORED_REPEAT,GL_CLAMP_TO_EDGE};
        for(int i=0;i<18;i++){
            GLuint s=samplers[i];
            glSamplerParameteri(s,GL_TEXTURE_WRAP_S,wrap[i%3]);
            glSamplerParameteri(s,GL_TEXTURE_WRAP_T,wrap[i/3%3]);
            glSamplerParameteri(s,GL_TEXTURE_MIN_FILTER,i/9?GL_LINEAR:GL_NEAREST);
            glSamplerParameteri(s,GL_TEXTURE_MAG_FILTER,i/9?GL_LINEAR:GL_NEAREST);
        }
        glGenFramebuffers(1,&fbo);
        uint32_t black=0;image(0,1,1,&black);
        // Tune both offscreen grids together, independently of the XR eyes.
        // The diagnostic override is a percentage of the previous raster.
        int percent=133;
        if(auto v=std::getenv("NEON_RASTER")){
            char* end=nullptr;
            long n=std::strtol(v,&end,10);
            if(!*end && n>=100 && n<=150)percent=int(n);
        }
        auto raster=[=](int n){return (n*percent+400)/800*8;};
        feedbackW=raster(1152);feedbackH=raster(768);
        auto& back=image(1,raster(1792),raster(1008));
        std::cerr<<"[neon] feedback "<<feedbackW<<"x"<<feedbackH<<" mix "<<back.w<<"x"<<back.h<<"\n";
        glGenTextures(2,history);
        std::vector<uint16_t> zero(back.w*back.h);
        for(auto id:history){
            glBindTexture(GL_TEXTURE_2D,id);
            glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_NEAREST);
            glTexImage2D(GL_TEXTURE_2D,0,GL_RG8,back.w,back.h,0,GL_RG,GL_UNSIGNED_BYTE,zero.data());
        }
    }
    static GLenum blend(unsigned b){
        constexpr GLenum factors[]={GL_ZERO,GL_ONE,GL_ONE,GL_ONE,GL_SRC_COLOR,GL_ONE_MINUS_SRC_COLOR,
            GL_SRC_ALPHA,GL_ONE_MINUS_SRC_ALPHA,GL_DST_COLOR,GL_ONE_MINUS_DST_COLOR,GL_DST_ALPHA,GL_ONE_MINUS_DST_ALPHA};
        return b<12?factors[b]:GL_ONE;
    }
    void replay(const nd3d::Frame& frame){
        using nd3d::Op;
        glBindVertexArray(vao);glBindBuffer(GL_ARRAY_BUFFER,vbo);
        glBufferData(GL_ARRAY_BUFFER,frame.vertices.size()*32,frame.vertices.data(),GL_STREAM_DRAW);
        glBindFramebuffer(GL_FRAMEBUFFER,fbo);
        glActiveTexture(GL_TEXTURE9);glBindTexture(GL_TEXTURE_2D,history[0]);
        const GLenum mrt[]={GL_COLOR_ATTACHMENT0,GL_COLOR_ATTACHMENT1,GL_COLOR_ATTACHMENT2,GL_COLOR_ATTACHMENT3};
        unsigned target=1,bound=0;
        GLuint active=0,textures[9]{},filters[9]{};
        // Uploads and copies use unit 10, leaving these draw bindings intact.
        auto sample=[&](int unit,GLuint id,GLuint sampler){
            if(textures[unit]!=id){
                glActiveTexture(GL_TEXTURE0+unit);
                glBindTexture(GL_TEXTURE_2D,id);
                textures[unit]=id;
            }
            if(filters[unit]!=sampler){
                glBindSampler(unit,sampler);
                filters[unit]=sampler;
            }
        };
        auto bind=[&](unsigned key){
            if(bound==key)return;
            const auto& t=images.at(key);
            glFramebufferTexture2D(GL_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_TEXTURE_2D,t.id,0);
            for(int j=0;j<2;j++)glFramebufferTexture2D(GL_FRAMEBUFFER,mrt[j+1],GL_TEXTURE_2D,t.layers[j],0);
            glFramebufferTexture2D(GL_FRAMEBUFFER,mrt[3],GL_TEXTURE_2D,key==1?history[1]:0,0);
            glDrawBuffers(key==1?4:3,mrt);
            glViewport(0,0,t.w,t.h);
            bound=key;
        };
        // A resolve can be sampled immediately from the working surface.
        // Wait for the next write, even across a tick boundary. A clear lets
        // us exchange ownership of all three textures without a GPU copy.
        auto finish=[&](bool clearing){
            if(!pending.surface)return;
            auto& t=images.at(pending.surface);
            auto& to=image(pending.texture,t.w,t.h);
            if(clearing){
                std::swap(t,to);
                bound=0;
            }else{
                // A pass that continues drawing needs both copies intact.
                bind(pending.surface);
                glActiveTexture(GL_TEXTURE10);
                for(int j=0;j<3;j++){
                    glReadBuffer(mrt[j]);
                    glBindTexture(GL_TEXTURE_2D,j?to.layers[j-1]:to.id);
                    glCopyTexSubImage2D(GL_TEXTURE_2D,0,0,0,0,0,t.w,t.h);
                }
                glReadBuffer(GL_COLOR_ATTACHMENT0);
            }
            to.tick=pending.tick;
            pending={};
        };
        bool clearBack=false;
        auto clearBlack=[]{
            glClearColor(0,0,0,0);
            glClear(GL_COLOR_BUFFER_BIT);
        };
        for(size_t index=0;index<frame.cmds.size();++index){
            const auto& cmd=frame.cmds[index];
            auto a=cmd.a;
            if(pending.surface && (a==pending.surface || a==pending.texture) &&
               (cmd.op==Op::kCreate || cmd.op==Op::kUpload || cmd.op==Op::kDestroy))finish(false);
            switch(cmd.op){
            case Op::kCreate:
            case Op::kDestroy:
                if(images.count(a)){
                    discard(images[a]);images.erase(a);
                    std::fill_n(textures,9,0);
                }
                if(bound==a)bound=0;
                // A texture has no content until its first upload or resolve.
                // Reads before that use the black fallback, including tick 0.
                if(cmd.op==Op::kDestroy || !cmd.d)break;
                if(cmd.b==512 && cmd.c==512)image(a,feedbackW,feedbackH);
                else image(a,cmd.b,cmd.c);
                break;
            case Op::kUpload:image(a,cmd.b,cmd.c,frame.texels.data()+cmd.d);break;
            case Op::kTarget:target=a;break;
            case Op::kClear:
                if(pending.surface==target)finish(true);
                else if(pending.texture==target)finish(false);
                // The guest clears the backbuffer before its feedback passes.
                // Keep that clear with its final draw on tile-based GPUs.
                if(target==1){
                    clearBack=!a;
                    if(clearBack)break;
                }
                bind(target);
                if(!a)clearBlack();
                else{
                    glClearColor((a>>16&255)/255.f,(a>>8&255)/255.f,(a&255)/255.f,(a>>24)/255.f);
                    glClear(GL_COLOR_BUFFER_BIT);
                    const float zero[4]={};
                    for(int j=1;j<=2;j++)glClearBufferfv(GL_COLOR,j,zero);
                }
                break;
            case Op::kResolve:
                finish(false);
                pending={target,a,frame.number};
                if(target==1){
                    if(clearBack){bind(target);clearBlack();clearBack=false;}
                    finish(false);
                }
                break;
            case Op::kDraw:{
                if(pending.surface==target || pending.texture==target)finish(false);
                bind(target);
                const auto& d=frame.states[cmd.c];
                int variant=d.pixel_shader>=0 && d.pixel_shader<26?d.pixel_shader:26;
                const auto& program=target!=1?effect[variant]:
                                    variant==26?present:variant==2?crossfade:output;
                if(active!=program.id){active=program.id;glUseProgram(active);}
                // These presentation passes draw a single non-overlapping quad.
                bool replace=target==1 && clearBack && cmd.b==6 && program.id!=output.id && d.src==1 && d.dst==1;
                if(target==1 && clearBack){clearBlack();clearBack=false;}
                if(d.blend && !replace){glEnable(GL_BLEND);glBlendFunc(blend(d.src),blend(d.dst));}
                else glDisable(GL_BLEND);
                if(target==1)glDisablei(GL_BLEND,3);
                float old[3]{};
                bool readsLayer=false;
                for(int i=0;i<3;i++){
                    bool alias=pending.surface && d.texture[i]==pending.texture;
                    auto it=images.find(alias?pending.surface:d.texture[i]);
                    auto s=d.sampler[i];
                    auto& src=it==images.end() || it->first==target?images.at(0):it->second;
                    auto sampler=samplers[std::min(2,int(s.address_u))+3*std::min(2,int(s.address_v))+(s.filter?9:0)];
                    sample(i,src.id,sampler);
                    readsLayer|=src.layers[0]!=0;
                    old[i]=(alias?pending.tick:src.tick)!=frame.number;
                    for(int j=0;j<2;j++){
                        int unit=3+j*3+i;
                        sample(unit,src.layers[j]?src.layers[j]:images.at(0).id,sampler);
                    }
                }
                glUniform3fv(program.previous,1,old);
                float scale=1;
                if(target==1 && d.vs[3][3]>0){
                    float x=fabsf(d.vs[0][0])*320/d.vs[3][3],y=fabsf(d.vs[1][1])*246/d.vs[3][3];
                    if(x>.8f && x<1 && y>.8f && y<1)scale=1/std::min(x,y);
                }
                bool mixer=readsLayer && cmd.b==6;
                for(unsigned j=0;mixer && j<cmd.b;j++){
                    auto& v=frame.vertices[a+j];
                    auto m=d.vs[3];
                    mixer=fabsf(m[0]*v.x+m[1]*v.y+m[2]*v.z+m[3]-500)<.01f;
                }
                if(program.id==output.id)glUniform1i(glGetUniformLocation(output.id,"shader"),variant);
                glUniform1i(program.passKind,mixer);
                glUniform1f(program.fill,scale);
                glUniform4fv(program.vs,8,d.vs[0]);glUniform4fv(program.ps,5,d.ps[0]);
                // Some presets record hundreds of six-vertex masks with
                // identical state. Keep the exact triangle order. Stop at
                // every resolve, state change or gap in the vertex stream.
                // The six-vertex test matters to mixer and output draws,
                // so never combine anything sampling a layer or targeting 1.
                unsigned vertices=cmd.b;
                if(target!=1 && !readsLayer){
                    while(index+1<frame.cmds.size()){
                        auto& next=frame.cmds[index+1];
                        if(next.op!=Op::kDraw || next.a!=a+vertices ||
                           std::memcmp(&frame.states[next.c],&d,sizeof d))break;
                        vertices+=next.b;
                        ++index;
                    }
                }
                glDrawArrays(GL_TRIANGLES,a,vertices);break;
            }
            }
        }
        if(clearBack){bind(1);clearBlack();}
        glDisable(GL_BLEND);
        std::swap(history[0],history[1]);
        auto& mix=images.at(1);
        relief.advance(mix.layers[0],mix.layers[1],mix.id);
    }
    ~NeonGL(){
        glDeleteTextures(2,history);
        for(auto& entry:images)discard(entry.second);
        glDeleteSamplers(18,samplers);glDeleteFramebuffers(1,&fbo);
        glDeleteBuffers(1,&vbo);glDeleteVertexArrays(1,&vao);
        for(auto& p:effect)glDeleteProgram(p.id);
        glDeleteProgram(present.id);glDeleteProgram(crossfade.id);glDeleteProgram(output.id);
    }
};
}
