#pragma once
#include <GL/glew.h>
#include "panel.h"
#include "volume_gl.h"
#ifdef LIGHT_NEON
#include "neon/replay.h"
#else
#include "wave_gl.h"
#endif
extern "C" {
#include "vr_math.h"
#include "vr_gl.h"
#include "vr_xr.h"
}

namespace light {
struct Renderer {
    GLuint program,vao,vbo,tex[3],fbo;
    vr_recentre_t anchor{};
#ifdef LIGHT_NEON
    NeonGL neon;
    GLuint grid=0;
    GLsizei indices=0;
    void replay(NeonStream& stream,uint64_t tick){
        for(auto& frame:stream.consume(tick))neon.replay(frame);
        glDisable(GL_BLEND);glBindFramebuffer(GL_FRAMEBUFFER,0);
        for(int i=0;i<9;i++)glBindSampler(i,0);
        glActiveTexture(GL_TEXTURE5);
        glBindTexture(GL_TEXTURE_2D,neon.relief.field[0]);
        for(int i=0;i<2;i++){
            glActiveTexture(GL_TEXTURE3+i);
            glBindTexture(GL_TEXTURE_2D,neon.images.at(1).layers[i]);
        }
        for(int i=0;i<3;i++){
            glActiveTexture(GL_TEXTURE0+i);
            glBindTexture(GL_TEXTURE_2D,i?tex[i]:neon.images.at(1).id);
        }
        glBindVertexArray(vao);glUseProgram(program);
    }
#endif
#ifndef LIGHT_NEON
    VolumeGL flights;
    WaveGL waves;
    GLuint strokeArray,strokeBuffer;
    Sectors sectors;
    void offsetStrokes(int first){
        auto attr=[&](int i,int n,size_t offset){
            glVertexAttribPointer(i,n,GL_FLOAT,GL_FALSE,sizeof(Stroke),
                reinterpret_cast<void*>(first*sizeof(Stroke)+offset));
        };
        attr(0,3,0);attr(1,2,offsetof(Stroke,radius));attr(2,2,offsetof(Stroke,bottomLeft));
    }
    void drawStrokes(const float* r,const float* e,const float* fov){
        Sectors::View view(r,e,fov,width);
        glBindVertexArray(strokeArray);
        glBindBuffer(GL_ARRAY_BUFFER,strokeBuffer);
        for(int side:{-1,1}){
            glUniform1f(loc("hemisphere"),float(side));
            int first=-1;
            for(int i=0;i<=Sectors::count;i++){
                if(i<Sectors::count && view.visible(i,side)){
                    if(first<0)first=sectors.start[i];
                }else if(first>=0){
                    if(sectors.start[i]>first){
                        offsetStrokes(first);
                        glDrawArraysInstanced(GL_TRIANGLE_STRIP,0,4,sectors.start[i]-first);
                    }
                    first=-1;
                }
            }
        }
    }
    float accent=0;
#endif
    Panel panel;
    VolumeGL volume;
    int sky=0,objects=0,count=0;
    bool visible=false;
    GLint loc(const char* name){return glGetUniformLocation(program,name);}
    Renderer(){
        program=glCreateProgram();
        shader(program,GL_VERTEX_SHADER,"#version 330 core\n"
#ifdef LIGHT_NEON
            "#define NEON_LAYERS\n"
#endif
            R"(
            layout(location=0) in vec3 position;
            layout(location=1) in vec2 coord;
            layout(location=2) in vec3 rgb;
            uniform mat4 projection;
#ifdef NEON_LAYERS
            out vec2 foregroundUV,middleUV;
#else
            uniform vec2 imageSize;
            uniform float hemisphere;
#endif
            uniform mat3 rotation;
            uniform vec3 eye;
            uniform float depth,scale;
            uniform int pass;
            out vec2 uv;
            out vec3 colour;
            const vec2 corners[4]=vec2[4](vec2(0,0),vec2(1,0),vec2(0,1),vec2(1,1));
#ifdef NEON_LAYERS
            uniform sampler2D relief;
            // Use the same world-space field for both eyes, including the
            // mirrored half behind the listener. The flat control collapses
            // all three colours to one radius without touching the mix.
            vec2 layer(vec3 dir,float focus){
                float inverse=mix(1./9.,focus,depth)/scale;
                vec3 o=eye*min(inverse,.86/max(length(eye),.001));
                float k=dot(o,dir);
                vec3 p=o+dir*(sqrt(1.-dot(o,o)+k*k)-k);
                float a=(coord.x-.5)*3.14159265;
                vec2 h=vec2(sin(a),-cos(a));
                float delta=atan(dot(p.xz,vec2(-h.y,h.x)),dot(p.xz,h));
                return vec2(coord.x+delta/3.14159265,.5-.5*asin(clamp(p.y,-1.,1.)));
            }
#endif
            void main(){
                uv=coord;
                colour=rgb;
                vec3 p=position;
#ifdef NEON_LAYERS
                if(pass==0){
                    vec3 dir=position/9.;
                    vec3 focus=textureLod(relief,coord,0.).rgb;
                    // Estimate the intersection at the centre of the ray,
                    // then sample the field at the displaced longitude.
                    // This keeps relief attached to its source during a lean.
                    foregroundUV=layer(dir,textureLod(relief,layer(dir,focus.r),0.).r);
                    middleUV=layer(dir,textureLod(relief,layer(dir,focus.g),0.).g);
                    uv=layer(dir,textureLod(relief,layer(dir,focus.b),0.).b);
                    gl_Position=projection*vec4(transpose(rotation)*dir,1.);
                    return;
                }
#else
                if(pass==1){
                    // Emit a strip at its own depth with a one-texel tent
                    // filter at the edges. The two instances meet at the
                    // side meridians. Their outer lobes share the seam.
                    vec2 size=vec2(position.z,1.);
                    uv=position.xy-.5+corners[gl_VertexID]*(size+1.);
                    colour=vec3(position.xy+.5,position.x+size.x-.5);
                    vec2 angle=(uv/imageSize-.5)*vec2(3.14159265,-2.);
                    vec3 ray=vec3(sin(angle.x)*cos(angle.y),sin(angle.y),
                                  hemisphere*cos(angle.x)*cos(angle.y));
                    vec2 distances=gl_VertexID<2?coord:rgb.xy;
                    float edge=(gl_VertexID&1)==0?distances.x:distances.y;
                    float r=max(.5,scale/mix(1./9.,1./edge,depth));
                    p=ray*r;
                    gl_Position=projection*vec4(transpose(rotation)*(p-eye),1.);
                    return;
                }
#endif
                if(pass==3){
                    uv=corners[gl_VertexID];
                    p=vec3((uv-.5)*vec2(1.28,-1.128),-1.38);
                }else{
                    // Blend reciprocal radius so the control is linear in disparity.
                    float r=length(p);
                    p*=scale/mix(r/9.,1.,depth);
                }
                gl_Position=projection*vec4(transpose(rotation)*(p-eye),1.);
            })");
        shader(program,GL_FRAGMENT_SHADER,"#version 330 core\n"
#ifdef LIGHT_NEON
            "#define NEON_LAYERS\n"
#else
            "#define VLM_STROKES\n"
#endif
            R"(
#ifdef NEON_LAYERS
            uniform sampler2D foreground,middle;
            in vec2 foregroundUV,middleUV;
            vec3 shell(sampler2D source,vec2 at){
                return texture(source,at).rgb*(1.-smoothstep(.47,.7,abs(at.y-.5)));
            }
#endif
            uniform sampler2D sky,object,ui;
            uniform int pass;
            uniform float gain,background;
            in vec2 uv;
            in vec3 colour;
            out vec4 pixel;
            void main(){
                if(pass==0){
#ifdef NEON_LAYERS
                    pixel=vec4((shell(sky,uv)+shell(middle,middleUV)+shell(foreground,foregroundUV))*background,1.);
#else
                    float fade=1.-smoothstep(.47,.7,abs(uv.y-.5));
                    pixel=vec4(texture(sky,uv).rgb*(fade*background),1.);
#endif
                }else if(pass==1){
#ifdef VLM_STROKES
                    vec2 sampleAt=clamp(uv,colour.xy,colour.zy);
                    vec2 weight=max(vec2(0.),1.-abs(uv-sampleAt));
                    vec2 coord=sampleAt/vec2(textureSize(object,0));
                    vec3 c=texture(object,coord).rgb;
                    pixel=vec4(c*(background*weight.x*weight.y),0.);
#else
                    pixel=vec4(texture(object,uv).rgb*background,1.);
#endif
                }else if(pass==2){
                    float d=abs(uv.y);
                    float energy=.24*exp(-3.*d*d)+.76*exp(-46.*d*d);
                    pixel=vec4(colour*energy*gain,0.);
                }else pixel=texture(ui,uv);
            })");
        glLinkProgram(program);
        GLint ok;glGetProgramiv(program,GL_LINK_STATUS,&ok);
        if(!ok)throw std::runtime_error("Shader link failed");
        glUseProgram(program);
#ifdef LIGHT_NEON
        glUniform1i(loc("relief"),5);
        glGenBuffers(1,&grid);
        glUniform1i(loc("foreground"),3);glUniform1i(loc("middle"),4);
#else
        glUniform2f(loc("imageSize"),width,height);
        glGenVertexArrays(1,&strokeArray);glBindVertexArray(strokeArray);
        glGenBuffers(1,&strokeBuffer);glBindBuffer(GL_ARRAY_BUFFER,strokeBuffer);
        for(int i=0;i<3;i++){
            glEnableVertexAttribArray(i);
            glVertexAttribDivisor(i,1);
        }
#endif
        glGenFramebuffers(1,&fbo);glGenVertexArrays(1,&vao);glBindVertexArray(vao);
        glGenBuffers(1,&vbo);glBindBuffer(GL_ARRAY_BUFFER,vbo);
        glBufferData(GL_ARRAY_BUFFER,4*sizeof(Vertex),nullptr,GL_STREAM_DRAW);
        for(int i=0;i<3;i++){
            glEnableVertexAttribArray(i);
            glVertexAttribPointer(i,i==1?2:3,GL_FLOAT,GL_FALSE,sizeof(Vertex),
                reinterpret_cast<void*>((i==0?0:i==1?3:5)*sizeof(float)));
        }
        glGenTextures(3,tex);
        for(int i=0;i<3;i++){
            glActiveTexture(GL_TEXTURE0+i);glBindTexture(GL_TEXTURE_2D,tex[i]);
            glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR);
            glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
            glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,i?GL_CLAMP_TO_EDGE:GL_MIRRORED_REPEAT);
            glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
            glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA8,i==2?Panel::w:width,i==2?Panel::h:height,
                         0,GL_BGRA,GL_UNSIGNED_BYTE,nullptr);
            glUniform1i(loc(i==0?"sky":i==1?"object":"ui"),i);
        }
    }
    void upload(const Scene& scene){
        volume.upload(scene.lights,scene.tick);
        glBindBuffer(GL_ARRAY_BUFFER,vbo);
#ifdef LIGHT_NEON
        // Only the ribbon tail animates. Projection, eye, size and depth are
        // uniforms. Rebuild the sky prefix whenever storage is allocated.
        if(!sky || count!=sky+int(scene.mesh.size())){
            Scene fixed;
            std::vector<uint16_t> cells;
            fixed.panorama(cells);
            glBindVertexArray(vao);
            glBindBuffer(GL_ELEMENT_ARRAY_BUFFER,grid);
            glBufferData(GL_ELEMENT_ARRAY_BUFFER,cells.size()*sizeof(uint16_t),cells.data(),GL_STATIC_DRAW);
            indices=GLsizei(cells.size());
            sky=objects=fixed.sky;
            count=sky+int(scene.mesh.size());
            glBufferData(GL_ARRAY_BUFFER,count*sizeof(Vertex),nullptr,GL_DYNAMIC_DRAW);
            glBufferSubData(GL_ARRAY_BUFFER,0,sky*sizeof(Vertex),fixed.mesh.data());
        }
        glBufferSubData(GL_ARRAY_BUFFER,sky*sizeof(Vertex),scene.mesh.size()*sizeof(Vertex),scene.mesh.data());
        replay(*scene.stream,scene.tick);
#else
        sky=scene.sky;objects=scene.objects;count=int(scene.mesh.size());
        glBufferData(GL_ARRAY_BUFFER,scene.mesh.size()*sizeof(Vertex),scene.mesh.data(),GL_STREAM_DRAW);
        accent=scene.accent;
        flights.upload(scene.flights,scene.tick);
        waves.upload(scene.waves,scene.coverage);
        sectors=scene.sectors;
        glBindBuffer(GL_ARRAY_BUFFER,strokeBuffer);
        glBufferData(GL_ARRAY_BUFFER,scene.strokes.size()*sizeof(Stroke),scene.strokes.data(),GL_STREAM_DRAW);
        for(int i=0;i<2;i++){
            glActiveTexture(GL_TEXTURE0+i);
            glTexSubImage2D(GL_TEXTURE_2D,0,0,0,width,height,GL_BGRA,GL_UNSIGNED_BYTE,
                            i?scene.picture.data():scene.back.data());
        }
#endif
    }
    void settings(const Settings& s,const std::vector<fs::path>& files,bool ready,
                  vr_pose_t head={},double dt=0,bool active=true){
        float yaw[4],rotation[9],offset[3],centre[3];
        vr_quat_from_yaw(-anchor.yaw,yaw);vr_mat3_from_quat(yaw,rotation);
        for(int i=0;i<3;i++)offset[i]=head.position[i]-anchor.origin[i];
        vr_mat3_mulv(rotation,offset,centre);
        float overlay=1,scale=s.size*.01f,depth=s.depth*.01f;
#ifdef LIGHT_NEON
        // A common parallax budget keeps projected light, ribbons and passing
        // samples aligned. Limit the full-field disparity at small sizes.
        depth*=scale/(scale+1.1f);
#else
        flights.prepare(s.size*.01f,s.depth*.01f,std::min(1.f,s.depth*.01f),s.panel,centre,dt,active && !s.paused);
        float phase=std::clamp(float(flights.clock.shown-double(flights.tick))*.5f+1.f,0.f,1.f);
        waves.prepare(scale,depth,phase,centre,s.panel);
        overlay=accent;
#endif
        volume.prepare(scale,depth,s.nearLights*.01f*overlay,s.panel,centre,dt,active && !s.paused);
        glUseProgram(program);
        visible=s.panel;
        if(visible && panel.update(s,files,ready)){
            glActiveTexture(GL_TEXTURE2);
            glTexSubImage2D(GL_TEXTURE_2D,0,0,0,Panel::w,Panel::h,GL_BGRA,GL_UNSIGNED_BYTE,panel.pixels.data());
        }
        glUniform1f(loc("scale"),scale);
#ifdef LIGHT_NEON
        depth=std::min(depth,(1.28f*scale-1.f/9)/(2.26f-1.f/9));
#endif
        glUniform1f(loc("depth"),depth);
#ifdef LIGHT_NEON
        glUniform1f(loc("background"),1.f);
        glUniform1f(loc("gain"),s.orbit*.001f);
#else
        glUniform1f(loc("background"),1.f-.0027f*s.nearLights*overlay);
        glUniform1f(loc("gain"),s.orbit*.01f*overlay);
#endif
    }
    void eye(const vr_view_t& v,int x,int w,int h){
        glViewport(x,0,w,h);
        float yaw[4],orient[4],r[9],base[9],offset[3],e[3],proj[16];
        vr_quat_from_yaw(-anchor.yaw,yaw);vr_quat_mul(yaw,v.pose.orientation,orient);
        vr_mat3_from_quat(orient,r);vr_mat3_from_quat(yaw,base);
        for(int i=0;i<3;i++)offset[i]=v.pose.position[i]-anchor.origin[i];
        vr_mat3_mulv(base,offset,e);vr_projection_fov(v.fov,.05f,50,proj);
        glUniformMatrix3fv(loc("rotation"),1,GL_FALSE,r);
        glUniformMatrix4fv(loc("projection"),1,GL_FALSE,proj);
        glUniform3fv(loc("eye"),1,e);
        if(!sky){
            glEnable(GL_SCISSOR_TEST);glScissor(x,0,w,h);
            glClearColor(0,0,0,1);glClear(GL_COLOR_BUFFER_BIT);glDisable(GL_SCISSOR_TEST);
        }
        auto pass=loc("pass");
        glUniform1i(pass,0);
#ifdef LIGHT_NEON
        if(indices)glDrawElements(GL_TRIANGLES,indices,GL_UNSIGNED_SHORT,nullptr);
#else
        glDrawArrays(GL_TRIANGLES,0,sky);
#endif
        glEnable(GL_BLEND);glBlendFunc(GL_ONE,GL_ONE);
#ifndef LIGHT_NEON
        glUniform1i(pass,1);drawStrokes(r,e,v.fov);
        if(waves.enabled){
            waves.draw(proj,r,e);
            glUseProgram(program);
        }
        if(flights.enabled){
            flights.draw(proj,r,e);
            glUseProgram(program);
        }
        glBindVertexArray(vao);
#endif
        glUniform1i(pass,2);glDrawArrays(GL_TRIANGLES,objects,count-objects);
        if(volume.enabled){
            volume.draw(proj,r,e);
            glUseProgram(program);glBindVertexArray(vao);
        }
        if(visible){
            glBlendFunc(GL_ONE,GL_ONE_MINUS_SRC_ALPHA);
            glUniform1i(pass,3);glDrawArrays(GL_TRIANGLE_STRIP,0,4);
        }
        glDisable(GL_BLEND);
    }
    ~Renderer(){
#ifdef LIGHT_NEON
        glDeleteBuffers(1,&grid);
#else
        glDeleteVertexArrays(1,&strokeArray);glDeleteBuffers(1,&strokeBuffer);
#endif
        glDeleteTextures(3,tex);glDeleteBuffers(1,&vbo);glDeleteVertexArrays(1,&vao);
        glDeleteProgram(program);glDeleteFramebuffers(1,&fbo);
    }
};
}
