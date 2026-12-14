#pragma once
#include "vlm_geom.h"
#include <cstdint>
#include <vector>

namespace vlm_space {
// Projection divisors for Alpha and Epsilon. Other marks have no divisor.
constexpr uint16_t model=65535;
struct Field {
    struct Tag {uint16_t colour,range;};
    std::vector<Tag> tags;
    std::vector<uint16_t> ranges;
    uint32_t base=0;

    // Optional provenance through the delay lines and Beta's exact
    // source/destination addresses, shared by both stereo renderers.
    struct Layer {uint8_t slot,age;int8_t dx,dy;};
    struct Mark {Tag pixel;Layer layer;};
    std::vector<Mark> drawing,previous;
    std::vector<Layer> layers;
    Layer current{};
    uint32_t source=0;
    bool history=false;
    void begin(uint32_t screen,int width){
        auto g=vlm_geom::G();
        source=base;
        base=screen-uint32_t(g.ey)*g.row-uint32_t(g.ex)*2;
        auto size=(384+2*g.ey)*g.row/2;
        if(history){
            previous.swap(drawing);
            drawing.assign(size,{});
            layers.assign(width*240,{});
        }else tags.assign(size,{});
        ranges.assign(width*240,0);
    }
    void effect(uint32_t slot,uint32_t age){
        current={uint8_t(slot),uint8_t(age>255?255:age),0,0};
    }
    void write(uint32_t address,uint16_t colour,uint16_t range){
        auto i=(address-base)/2;
        if(history){
            if(i<drawing.size())drawing[i]={{colour,range},current};
        }else if(i<tags.size())tags[i]={colour,range};
    }
    void copy(uint32_t dst,uint32_t src,uint16_t colour){
        auto i=(dst-base)/2,j=(src-source)/2;
        if(i>=drawing.size() || j>=previous.size())return;
        auto mark=previous[j];
        // A positive shade can create visible colour from a blank canvas.
        if(!mark.pixel.range)mark={{colour,model},current};
        mark.pixel.colour=colour;
        if(mark.layer.age<255)++mark.layer.age;
        const auto pitch=vlm_geom::Row()/2;
        auto step=[](uint32_t a,uint32_t b){
            int d=int(a)-int(b);
            return int8_t(d<-64?-64:d>64?64:d);
        };
        mark.layer.dx=step(i%pitch,j%pitch);
        mark.layer.dy=step(i/pitch,j/pitch);
        drawing[i]=mark;
    }
    void sample(unsigned out,uint32_t address,uint16_t colour){
        auto i=(address-base)/2;
        if(history){
            if(i<drawing.size() && drawing[i].pixel.colour==colour){
                ranges[out]=drawing[i].pixel.range;
                layers[out]=drawing[i].layer;
            }
        }else if(i<tags.size() && tags[i].colour==colour)ranges[out]=tags[i].range;
    }
};
inline thread_local Field* capture=nullptr;
struct Scope {
    Scope(Field* field,uint32_t screen,int width){
        if(field)field->begin(screen,width);
        capture=field;
    }
    ~Scope(){capture=nullptr;}
};
}
