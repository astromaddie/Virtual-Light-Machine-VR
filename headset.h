#pragma once
#include "render.h"

namespace light {
struct Headset{
    vr_xr_t xr{};
    bool recenter=true;
    struct Readback {
        GLuint pbo=0;
        int w=0,h=0;
        void start(int width,int height){
            w=width;h=height;
            GLint pack,buffer;
            glGetIntegerv(GL_PACK_ALIGNMENT,&pack);
            glGetIntegerv(GL_PIXEL_PACK_BUFFER_BINDING,&buffer);
            glGenBuffers(1,&pbo);
            glBindBuffer(GL_PIXEL_PACK_BUFFER,pbo);
            glBufferData(GL_PIXEL_PACK_BUFFER,w*h*3,nullptr,GL_STREAM_READ);
            glPixelStorei(GL_PACK_ALIGNMENT,1);
            glReadPixels(0,0,w,h,GL_RGB,GL_UNSIGNED_BYTE,nullptr);
            glPixelStorei(GL_PACK_ALIGNMENT,pack);
            glBindBuffer(GL_PIXEL_PACK_BUFFER,buffer);
        }
        void save(int i){
            if(!pbo)return;
            glBindBuffer(GL_PIXEL_PACK_BUFFER,pbo);
            auto p=static_cast<const char*>(glMapBuffer(GL_PIXEL_PACK_BUFFER,GL_READ_ONLY));
            if(!p)throw std::runtime_error("Eye readback failed");
            std::ofstream f(i?"right.ppm":"left.ppm",std::ios::binary);
            f<<"P6\n"<<w<<" "<<h<<"\n255\n";
            for(int y=h-1;y>=0;y--)f.write(p+y*w*3,w*3);
            glUnmapBuffer(GL_PIXEL_PACK_BUFFER);
            glBindBuffer(GL_PIXEL_PACK_BUFFER,0);
            glDeleteBuffers(1,&pbo);
            if(!f || glGetError()!=GL_NO_ERROR)throw std::runtime_error("Eye capture failed");
        }
    } readback[2];
    void init(SDL_Window* window){
        vr_xr_api_t api{};vr_xr_api_loader(&api);
        vr_xr_config_t config{};
        config.app_name=title;config.resolution_scale=2160.f/VR_EYE_BASE_PX;config.fov_mode=3;
#ifdef LIGHT_NEON
        if(auto v=std::getenv("NEON_EYE")){
            char* end=nullptr;
            long px=std::strtol(v,&end,10);
            if(!*end && (px==1920 || px==2016 || px==2160))config.resolution_scale=float(px)/VR_EYE_BASE_PX;
        }
#endif
        if(!vr_gl_init(window)||!vr_xr_instance_create(&xr,&api,&config))
            throw std::runtime_error("OpenXR instance or GLX unavailable");
        int major,minor;vr_gl_version(&major,&minor);
        if(!vr_xr_session_create(&xr,vr_gl_graphics_binding()))
            throw std::runtime_error("OpenXR session failed");
        std::fprintf(stderr,"[vlm] eyes %ux%u %ux%u controllers=%d\n",xr.eye[0].width,xr.eye[0].height,
                     xr.eye[1].width,xr.eye[1].height,SDL_NumJoysticks());
    }
    vr_pose_t locate(Renderer& renderer){
        vr_pose_t head{};
        if(xr.frame.views_valid){
            vr_head_pose(xr.frame.views,&head);
            if(recenter && xr.frame.should_render){
                vr_recentre_from_head(&head,&renderer.anchor);recenter=false;
            }
        }
        return head;
    }
    bool draw(Renderer& renderer,bool capture){
        auto& frame=xr.frame;
        bool ready=frame.should_render && frame.views_valid;
        int acquired=0;
        for(int i=0;ready && i<2;i++){
            auto& sc=xr.eye[i];uint32_t idx;
            if(!vr_xr_swapchain_acquire(&xr,&sc,&idx)){ready=false;break;}
            ++acquired;
            glBindFramebuffer(GL_FRAMEBUFFER,renderer.fbo);
            glFramebufferTexture2D(GL_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_TEXTURE_2D,sc.images[idx].image,0);
            ready=glCheckFramebufferStatus(GL_FRAMEBUFFER)==GL_FRAMEBUFFER_COMPLETE;
            if(ready)renderer.eye(frame.views[i],0,sc.width,sc.height);
            if(ready && capture)readback[i].start(sc.width,sc.height);
            glFramebufferTexture2D(GL_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_TEXTURE_2D,0,0);
            glBindFramebuffer(GL_FRAMEBUFFER,0);
        }
        if(acquired){
            // Both eyes are queued before waiting for this GL context. Frame
            // imports the images in another process on the Vulkan compositor.
            glFinish();
            for(int i=0;i<acquired;i++)if(!vr_xr_swapchain_release(&xr,&xr.eye[i]))ready=false;
            if(glGetError()!=GL_NO_ERROR)ready=false;
        }
        XrCompositionLayerProjection layer{};
        XrCompositionLayerProjectionView views[2]{};
        if(ready)vr_xr_projection_layer(&xr,&layer,views);
        auto base=reinterpret_cast<const XrCompositionLayerBaseHeader*>(&layer);
        return vr_xr_frame_end(&xr,&base,ready?1:0) && ready;
    }
    ~Headset(){if(xr.instance){vr_xr_destroy(&xr);vr_gl_shutdown();}}
};
}
