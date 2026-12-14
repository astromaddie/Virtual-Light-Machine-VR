#pragma once
#include "player.h"
#include <ft2build.h>
#include FT_FREETYPE_H

namespace light {
struct Panel {
    static constexpr int w=1080,h=952;
    FT_Library lib=nullptr;
    FT_Face face=nullptr;
    std::vector<uint32_t> pixels;
    std::string key;
    Panel(){
        if(FT_Init_FreeType(&lib))throw std::runtime_error("FreeType");
        for(auto path:{"DejaVuSans-Bold.ttf","/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf",
                       "/usr/share/fonts/TTF/DejaVuSans-Bold.ttf"})
            if(!FT_New_Face(lib,path,0,&face))break;
        if(!face)throw std::runtime_error("DejaVu Sans Bold unavailable");
    }
    ~Panel(){if(face)FT_Done_Face(face);if(lib)FT_Done_FreeType(lib);}
    void box(int x,int y,int width,int height,uint32_t col,int radius=0){
        for(int j=0;j<height;j++){
            int dy=std::max(0,radius-std::min(j,height-1-j));
            int inset=radius-int(sqrtf(float(radius*radius-dy*dy)));
            std::fill_n(pixels.data()+(y+j)*w+x+inset,width-2*inset,0xff000000|col);
        }
    }
    void text(int x,int y,std::string label,int size,uint32_t col,int limit=980,bool right=false){
        FT_Set_Pixel_Sizes(face,0,size);
        std::vector<FT_ULong> codes;
        // Decode UTF-8 filenames before measuring and trimming at glyph boundaries.
        for(size_t i=0;i<label.size();){
            unsigned n=(uint8_t)label[i++];
            int extra=n<128?0:n<224?1:n<240?2:3;
            if(extra)n&=0x7f>>(extra+1);
            while(extra-- && i<label.size())n=n*64+((uint8_t)label[i++]&63);
            codes.push_back(n);
        }
        int length=0;
        for(size_t i=0;i<codes.size();i++){
            if(FT_Load_Char(face,codes[i],FT_LOAD_DEFAULT))continue;
            int advance=face->glyph->advance.x>>6;
            if(length+advance>limit-size && i+1<codes.size()){
                codes.resize(i+1);codes[i]=0x2026;length+=size;break;
            }
            length+=advance;
        }
        if(right)x-=length;
        for(auto code:codes){
            if(FT_Load_Char(face,code,FT_LOAD_RENDER))continue;
            auto g=face->glyph;
            const auto& b=g->bitmap;
            for(unsigned j=0;j<b.rows;j++)for(unsigned i=0;i<b.width;i++){
                int px=x+g->bitmap_left+i,py=y-g->bitmap_top+j;
                if(px<0 || px>=w || py<0 || py>=h)continue;
                auto& p=pixels[py*w+px];int a=b.buffer[j*b.pitch+i];
                auto blend=[&](int shift){
                    return ((((col>>shift)&255)*a+((p>>shift)&255)*(255-a))/255)<<shift;
                };
                p=0xff000000|blend(16)|blend(8)|blend(0);
            }
            x+=g->advance.x>>6;
        }
    }
    bool update(const Settings& s,const std::vector<fs::path>& files,bool ready){
        const char* names[]={"Music","Track","Effect","Depth","Ribbons","Near Lights","World Size","Sequence"};
        auto percent=[](int n){return std::to_string(n)+"%";};
        std::string values[]={
            s.source==Synth?"Built-in":s.source==Files?"Music Folder":s.source==Live?"System Audio":"AirPlay",
            s.source==Synth?"Night Circuit":s.source==AirPlay?(ready?"Steam Frame":"Waiting for Receiver"):
                 s.source==Live?(ready?"Speaker Output":"Connecting…"):
                 (ready?files.at(s.track).stem().string():"No Playable Music"),
            effect_name(effects()[s.preset]),percent(s.depth),percent(s.orbit),percent(s.nearLights),percent(s.size),
            s.sequence?"Random Blend":"Manual"};
        std::string id=std::to_string(s.row)+(s.paused?"-":"+");
        for(auto& v:values)id+="|"+v;
        if(id==key)return false;
        key=id;
        constexpr uint32_t mint=0x70f5dd,white=0xf4f7ff,muted=0xb0b9d0;
        pixels.assign(w*h,0);
        box(0,0,w,h,0x333951,36);box(3,3,w-6,h-6,0x101327,33);
        int bars[]={18,40,58,28,48,22};
        for(int i=0;i<6;i++)box(56+12*i,76-bars[i]/2,8,bars[i],i<3?mint:0xb89bff,4);
        text(155,92,panelTitle,47,white);
        if(s.paused)text(w-62,88,"Paused",32,mint,350,true);
        box(56,143,w-112,2,0x303953);
        for(int i=0;i<8;i++){
            int y=167+i*94;
            bool selected=s.row==i;
            if(selected){
                box(31,y,w-62,86,0x203f4c,16);
                box(31,y+13,7,60,mint,3);
                text(342,y+55,"‹",44,mint);text(993,y+55,"›",44,mint);
            }
            const char* label=(i==1 && s.source>=Live)?(s.source==AirPlay?"Receiver":"Output"):names[i];
            text(65,y+55,label,33,selected?mint:muted);
            text(963,y+55,values[i],34,selected?mint:white,576,true);
        }
        return true;
    }
};
}
