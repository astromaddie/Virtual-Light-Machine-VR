#pragma once
#include "volume.h"
#include <GL/glew.h>
#include <stdexcept>

namespace light {
inline void shader(GLuint program,GLenum type,const char* source){
    auto id=glCreateShader(type);
    glShaderSource(id,1,&source,nullptr);glCompileShader(id);
    GLint ok;glGetShaderiv(id,GL_COMPILE_STATUS,&ok);
    if(!ok){char log[2048];glGetShaderInfoLog(id,sizeof log,nullptr,log);throw std::runtime_error(log);}
    glAttachShader(program,id);glDeleteShader(id);
}

struct VolumeGL {
    GLuint program,vao,vbo;
    GLint projection,rotation,eye,centre,options,amount,menu;
    GLsizei count=0;
    bool enabled=false;
    LightClock clock;
    uint64_t tick=0;
    VolumeGL(){
        program=glCreateProgram();
        shader(program,GL_VERTEX_SHADER,R"(#version 330 core
            layout(location=0) in vec4 current;
            layout(location=1) in vec4 last;
            layout(location=2) in vec4 older;
            layout(location=3) in vec4 light;
            uniform mat4 projection;
            uniform mat3 rotation;
            uniform vec3 eye,centre,options;
            uniform float amount;
            uniform bool menu;
            out vec2 uv;
            flat out vec3 energy;
            flat out float spark;
            vec3 place(vec3 p){
                float r=length(p);
                float radius=options.x*r/mix(r/9.,1.,options.y);
                return p*(max(.42,radius)/r);
            }
            void main(){
                float phase=options.z;
                vec3 a=place(current.xyz),b=place(last.xyz),c=place(older.xyz);
                vec3 p=mix(c,b,min(phase,1.))+max(phase-1.,0.)*(a-b);
                vec3 offset=p-centre;
                float distance2=dot(offset,offset);
                // A single binocular fade, including the space between the
                // user and the open menu. No per-eye near clipping flashes.
                float fade=smoothstep(.28*.28,.46*.46,distance2);
                if(menu && offset.z<0. && p.z> -1.65){
                    vec2 atPanel=abs(centre.xy+offset.xy*((-1.38-centre.z)/offset.z));
                    fade*=smoothstep(.98,1.26,max(atPanel.x/.64,atPanel.y/.51));
                }
                vec3 ray=p-eye;
                float dist=max(.001,length(ray));
                vec3 forward=ray/dist;
                float radius=current.w*length(p)/length(current.xyz);
                float extent=clamp(radius,.007*dist,.066*dist);
                vec3 v=(a-c)*.5;
                vec3 tangent=v-forward*dot(v,forward);
                float speed=length(tangent);
                vec3 axis;
                if(speed>.00001)axis=tangent/speed;
                else axis=normalize(cross(forward,abs(forward.y)<.95?vec3(0,1,0):vec3(1,0,0)));
                vec3 normal=cross(forward,axis);
                // The long axis is the projected displacement of the 3D
                // sample. A path viewed end on projects to a round kernel.
                float stretch=last.w>.5?1.:sqrt(1.+14.*speed*speed/(extent*extent));
                uv=vec2((gl_VertexID&1)*2-1,(gl_VertexID&2)-1);
                vec3 local=ray+extent*(uv.x*stretch*axis+uv.y*normal);
                gl_Position=projection*vec4(transpose(rotation)*local,1.);
                spark=last.w>.5?1.:1.-smoothstep(0.,.041,older.w);
                float weight=last.w>.5?1.:clamp(3.25*speed/(extent*stretch),.12,.7);
                energy=light.rgb*(amount*fade*light.a*(weight+spark*.62));
            })");
        shader(program,GL_FRAGMENT_SHADER,R"(#version 330 core
            in vec2 uv;
            flat in vec3 energy;
            flat in float spark;
            out vec4 pixel;
            void main(){
                // Projected density of a luminous Gaussian, plus its softer
                // outer envelope. Transparent tails add in any depth order.
                float r2=dot(uv,uv);
                float core=exp2(-49.*r2);
                float halo=exp2(-6.5*r2);
                vec3 rgb=energy*(1.65*core+.26*halo);
                rgb+=spark*core*core*energy.gbr*.65;
                pixel=vec4(rgb,0.);
            })");
        glLinkProgram(program);
        GLint ok;glGetProgramiv(program,GL_LINK_STATUS,&ok);
        if(!ok)throw std::runtime_error("Volume program failed to link");
        projection=glGetUniformLocation(program,"projection");
        rotation=glGetUniformLocation(program,"rotation");
        eye=glGetUniformLocation(program,"eye");
        centre=glGetUniformLocation(program,"centre");
        options=glGetUniformLocation(program,"options");
        amount=glGetUniformLocation(program,"amount");
        menu=glGetUniformLocation(program,"menu");
        glGenVertexArrays(1,&vao);glBindVertexArray(vao);
        glGenBuffers(1,&vbo);glBindBuffer(GL_ARRAY_BUFFER,vbo);
        for(int i=0;i<4;i++){
            glEnableVertexAttribArray(i);
            glVertexAttribPointer(i,4,GL_FLOAT,GL_FALSE,sizeof(Light),
                                  reinterpret_cast<void*>(4*i*sizeof(float)));
            glVertexAttribDivisor(i,1);
        }
    }
    void upload(const std::vector<Light>& field,uint64_t sample){
        tick=sample;count=GLsizei(field.size());
        glBindBuffer(GL_ARRAY_BUFFER,vbo);
        glBufferData(GL_ARRAY_BUFFER,field.size()*sizeof(Light),field.data(),GL_STREAM_DRAW);
    }
    void prepare(float scale,float depth,float gain,bool panel,const float* head,double dt,bool running){
        float phase=clock.step(tick,dt,running);
        enabled=gain>0 && count>0;
        if(!enabled)return;
        glUseProgram(program);
        glUniform3fv(centre,1,head);
        glUniform3f(options,scale,depth,phase);
        glUniform1f(amount,gain);
        glUniform1i(menu,panel);
    }
    void draw(const float* proj,const float* basis,const float* position){
        glUseProgram(program);glBindVertexArray(vao);
        glUniformMatrix4fv(projection,1,GL_FALSE,proj);
        glUniformMatrix3fv(rotation,1,GL_FALSE,basis);
        glUniform3fv(eye,1,position);
        glDrawArraysInstanced(GL_TRIANGLE_STRIP,0,4,count);
    }
    ~VolumeGL(){
        glDeleteBuffers(1,&vbo);glDeleteVertexArrays(1,&vao);glDeleteProgram(program);
    }
};
}
