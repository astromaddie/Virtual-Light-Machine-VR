#pragma once
#include "../volume_gl.h"

namespace light {
// The three colours can occupy the same direction at different depths.
// Measure each separately on a small angular grid once per GX picture.
// This history contains inverse distances, never a second copy of the RGB.
struct NeonRelief {
    static constexpr int width=80,height=48;
    GLuint program,fbo,field[2];
    NeonRelief(){
        program=glCreateProgram();
        shader(program,GL_VERTEX_SHADER,R"(#version 330 core
            void main(){
                vec2 p=vec2((gl_VertexID<<1)&2,gl_VertexID&2);
                gl_Position=vec4(p*2.-1.,0.,1.);
            })");
        shader(program,GL_FRAGMENT_SHADER,R"(#version 330 core
            uniform sampler2D nearLight,midLight,farLight,prior;
            out vec4 focus;
            float power(vec3 c){return dot(c,vec3(1./3.));}
            void main(){
                vec2 stepUV=1./vec2(textureSize(prior,0));
                vec2 uv=gl_FragCoord.xy*stepUV;
                // Stable, interleaved strata keep a thin filament from
                // switching a whole patch between two depths in one tick.
                vec4 a=vec4(0.),b=vec4(0.);
                vec3 c=vec3(0.);
                for(int j=-1;j<=1;j++)for(int i=-1;i<=1;i++){
                    vec2 p=uv+stepUV*(vec2(i,j)/3.+vec2(j,-i)/9.);
                    a+=texture(nearLight,p);
                    b+=texture(midLight,p);
                    c+=texture(farLight,p).rgb;
                }
                vec3 light=vec3(power(a.rgb),power(b.rgb),power(c))/9.;
                vec2 distanceCue=(vec2(a.a,b.a)/9.+.003)/(light.xy+.006);
                // Bright ridges of each pattern lift independently. Divide
                // by local energy so even a dim preset can have relief.
                vec3 density=light/(light+vec3(.115,.078,.045));
                vec3 relief=vec3(.56,.29,.111)+density*vec3(1.07,.56,.25);
                relief.xy+=vec2(.63,.30)*clamp(distanceCue,0.,1.);
                // Keep the order of overlapping light. Limit the change
                // in parallax, never the speed or brightness of a flash.
                relief.y=min(relief.y,relief.x-.16);
                relief.z=min(relief.z,relief.y-.11);
                vec3 old=texture(prior,uv).rgb;
                vec3 l=texture(prior,uv-vec2(stepUV.x,0)).rgb;
                vec3 r=texture(prior,uv+vec2(stepUV.x,0)).rgb;
                vec3 btm=texture(prior,uv+vec2(0,stepUV.y)).rgb;
                vec3 top=texture(prior,uv-vec2(0,stepUV.y)).rgb;
                vec3 next=mix(mix(old,.25*(l+r+top+btm),.62),relief,.19);
                // A sharp depth step can fold a stripe over itself during
                // a lateral lean. Neighbours share half the permitted slope
                // on either side of their old midpoint. Cells get narrower
                // with latitude, even though the texture grid is uniform.
                float dx=.108*cos(1.-2.*uv.y),dy=.115;
                vec3 low=.5*(max(max(l,r)-dx,max(top,btm)-dy)-old);
                vec3 high=.5*(min(min(l,r)+dx,min(top,btm)+dy)-old);
                vec3 limit=vec3(.042,.025,.012);
                vec3 shift=clamp(next-old,max(low,-limit),min(high,limit));
                vec3 result=old+shift;
                // Enforce order from back to front. Each nearer channel
                // has a larger speed allowance, so it can follow the next.
                result.y=max(result.y,result.z+.055);
                result.x=max(result.x,result.y+.08);
                focus=vec4(result,1.);
            })");
        glLinkProgram(program);
        GLint linked;glGetProgramiv(program,GL_LINK_STATUS,&linked);
        if(!linked)throw std::runtime_error("Neon relief link failed");
        glUseProgram(program);
        const char* names[]={"nearLight","midLight","farLight","prior"};
        for(int i=0;i<4;i++)glUniform1i(glGetUniformLocation(program,names[i]),i);
        glGenFramebuffers(1,&fbo);
        glBindFramebuffer(GL_FRAMEBUFFER,fbo);
        glActiveTexture(GL_TEXTURE10);
        glGenTextures(2,field);
        const GLfloat rest[]={1.f/.96f,1.f/2.15f,1.f/9,1};
        for(auto id:field){
            glBindTexture(GL_TEXTURE_2D,id);
            glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR);
            glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
            glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_MIRRORED_REPEAT);
            glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
            glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA16F,width,height,0,GL_RGBA,GL_FLOAT,nullptr);
            attach(id);
            if(glCheckFramebufferStatus(GL_FRAMEBUFFER)!=GL_FRAMEBUFFER_COMPLETE)
                throw std::runtime_error("Neon relief framebuffer incomplete");
            glClearBufferfv(GL_COLOR,0,rest);
        }
        glBindFramebuffer(GL_FRAMEBUFFER,0);
    }
    static void attach(GLuint id){
        glFramebufferTexture2D(GL_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_TEXTURE_2D,id,0);
    }
    void advance(GLuint front,GLuint middle,GLuint back){
        // The replay VAO is still bound. The triangle needs no attributes.
        glBindFramebuffer(GL_FRAMEBUFFER,fbo);
        attach(field[1]);
        glViewport(0,0,width,height);
        glUseProgram(program);
        int i=0;
        for(auto id:{front,middle,back,field[0]}){
            glActiveTexture(GL_TEXTURE0+i);
            glBindSampler(i++,0);
            glBindTexture(GL_TEXTURE_2D,id);
        }
        glDrawArrays(GL_TRIANGLES,0,3);
        std::swap(field[0],field[1]);
    }
    ~NeonRelief(){
        glDeleteTextures(2,field);
        glDeleteFramebuffers(1,&fbo);
        glDeleteProgram(program);
    }
};
}
