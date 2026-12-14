#pragma once
#include "wave.h"
#include "volume_gl.h"
#include <cstddef>

namespace light {
// The same instanced edge draws a narrow luminous core and a swept surface
// joining it to its older position. One time and one fade serve both eyes.
struct WaveGL {
    GLuint program,vao,vbo;
    GLint projection,rotation,eye,centre,options,menu;
    GLsizei count=0;
    bool enabled=false;
    float coverage=0;
    WaveGL(){
        program=glCreateProgram();
        shader(program,GL_VERTEX_SHADER,R"(#version 330 core
            layout(location=0) in vec3 a;
            layout(location=1) in vec3 b;
            layout(location=2) in vec3 prevA;
            layout(location=3) in vec3 prevB;
            layout(location=4) in vec3 tailA;
            layout(location=5) in vec3 tailB;
            layout(location=6) in vec3 oldTailA;
            layout(location=7) in vec3 oldTailB;
            layout(location=8) in vec4 tint;
            uniform mat4 projection;
            uniform mat3 rotation;
            uniform vec3 eye,centre;
            uniform vec4 options;
            uniform bool menu;
            out float across;
            flat out vec3 energy;
            flat out int wake;
            vec3 place(vec3 p){
                float r=max(.001,length(p));
                return p*(max(.48,options.x*r/mix(r/9.,1.,options.y))/r);
            }
            void main(){
                vec3 u=place(mix(prevA,a,options.z)), v=place(mix(prevB,b,options.z));
                vec3 mid=(u+v)*.5;
                vec3 offset=mid-centre;
                float dist=length(offset);
                float fade=smoothstep(.34,.54,dist);
                if(menu && offset.z<0. && mid.z> -1.7){
                    vec2 atPanel=abs(centre.xy+offset.xy*((-1.38-centre.z)/offset.z));
                    fade*=smoothstep(.98,1.26,max(atPanel.x/.64,atPanel.y/.51));
                }
                bool second=(gl_VertexID&1)!=0;
                bool outside=(gl_VertexID&2)!=0;
                vec3 p=second?v:u;
                wake=gl_InstanceID&1;
                if(wake==0){
                    vec3 n=cross(v-u,mid-eye);
                    float w=clamp(.013*length(mid),.004,.032);
                    across=outside?1.:-1.;
                    p+=n*(across*w/max(.00001,length(n)));
                }else{
                    across=outside?1.:0.;
                    if(outside)p=place(mix(second?oldTailB:oldTailA,second?tailB:tailA,options.z));
                }
                energy=tint.rgb*(fade*options.w*tint.w);
                gl_Position=projection*vec4(transpose(rotation)*(p-eye),1.);
            })");
        shader(program,GL_FRAGMENT_SHADER,R"(#version 330 core
            in float across;
            flat in vec3 energy;
            flat in int wake;
            out vec4 pixel;
            void main(){
                float k=wake==0?.73*exp2(-6.*across*across):.22*(1.-across)*(1.-across);
                pixel=vec4(energy*k,0.);
            })");
        glLinkProgram(program);
        GLint ok;glGetProgramiv(program,GL_LINK_STATUS,&ok);
        if(!ok)throw std::runtime_error("Feedback wave program failed to link");
        projection=glGetUniformLocation(program,"projection");
        rotation=glGetUniformLocation(program,"rotation");
        eye=glGetUniformLocation(program,"eye");
        centre=glGetUniformLocation(program,"centre");
        options=glGetUniformLocation(program,"options");
        menu=glGetUniformLocation(program,"menu");
        glGenVertexArrays(1,&vao);glBindVertexArray(vao);
        glGenBuffers(1,&vbo);glBindBuffer(GL_ARRAY_BUFFER,vbo);
        static_assert(sizeof(Wave::Span)==28*sizeof(float));
        for(int i=0;i<9;i++){
            glEnableVertexAttribArray(i);
            glVertexAttribPointer(i,i==8?4:3,GL_FLOAT,GL_FALSE,sizeof(Wave::Span),
                                  reinterpret_cast<void*>(i*sizeof(Vec)));
            glVertexAttribDivisor(i,2);
        }
    }
    void upload(const std::vector<Wave::Span>& edges,float fill){
        coverage=fill;
        count=GLsizei(edges.size());
        glBindBuffer(GL_ARRAY_BUFFER,vbo);
        glBufferData(GL_ARRAY_BUFFER,edges.size()*sizeof(Wave::Span),edges.data(),GL_STREAM_DRAW);
    }
    void prepare(float scale,float depth,float phase,const float* head,bool panel){
        enabled=depth>0 && count>0;
        if(!enabled)return;
        glUseProgram(program);
        glUniform3fv(centre,1,head);
        glUniform1i(menu,panel);
        float gain=std::min(1.f,depth)*(1-.54f*coverage);
        glUniform4f(options,scale,depth,phase,gain);
    }
    void draw(const float* proj,const float* basis,const float* position){
        glUseProgram(program);glBindVertexArray(vao);
        glUniformMatrix4fv(projection,1,GL_FALSE,proj);
        glUniformMatrix3fv(rotation,1,GL_FALSE,basis);
        glUniform3fv(eye,1,position);
        glDrawArraysInstanced(GL_TRIANGLE_STRIP,0,4,2*count);
    }
    ~WaveGL(){
        glDeleteBuffers(1,&vbo);glDeleteVertexArrays(1,&vao);glDeleteProgram(program);
    }
};
}
