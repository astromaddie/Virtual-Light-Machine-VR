#pragma once
#include <systemd/sd-bus.h>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <string>

namespace light {
// Use the installed Frame receiver and its output follower. Never enable units
// at boot. Reuse a receiver that belongs to the user without taking it down.
struct Receiver {
    static constexpr auto service="org.freedesktop.systemd1";
    static constexpr auto manager="org.freedesktop.systemd1.Manager";
    static constexpr auto root="/org/freedesktop/systemd1";
    struct Unit {
        const char* name;
        std::string path;
        bool owned=false;
        bool start(sd_bus* bus){
            sd_bus_message* reply=nullptr;
            int result=sd_bus_call_method(bus,service,root,manager,"LoadUnit",nullptr,&reply,"s",name);
            const char* object=nullptr;
            if(result>=0 && sd_bus_message_read(reply,"o",&object)>0)path=object;
            sd_bus_message_unref(reply);
            if(path.empty())return false;
            auto state=status(bus);
            if(state=="active" || state=="activating")return true;
            if(state!="inactive")return false;
            result=sd_bus_call_method(bus,service,root,manager,"StartUnit",nullptr,nullptr,"ss",name,"fail");
            if(result<0){std::cerr<<"[vlm] receiver start "<<strerror(-result)<<"\n";return false;}
            owned=true;
            std::cerr<<"[vlm] started "<<name<<"\n";return true;
        }
        std::string status(sd_bus* bus){
            char* value=nullptr;
            if(sd_bus_get_property_string(bus,service,path.c_str(),"org.freedesktop.systemd1.Unit",
                                          "ActiveState",nullptr,&value)<0)return {};
            std::string state=value;free(value);return state;
        }
        void stop(sd_bus* bus){
            if(owned){
                int result=sd_bus_call_method(bus,service,root,manager,"StopUnit",nullptr,nullptr,"ss",name,"replace");
                std::cerr<<"[vlm] stop "<<name<<" "<<result<<"\n";
            }
            owned=false;path.clear();
        }
    };
    sd_bus* bus=nullptr;
    Unit audio{"steam-frame-airplay.service"},follow{"steam-frame-airplay-follow.service"};
    bool started=false;
    int refresh=0,retry=0;
    bool poll(){
        if(retry>0){--retry;return false;}
        if(!bus){
            int result=sd_bus_open_user(&bus);
            if(result<0){retry=240;std::cerr<<"[vlm] user bus "<<strerror(-result)<<"\n";return false;}
            sd_bus_set_method_call_timeout(bus,750000);
            if(!audio.start(bus)){close();retry=240;return false;}
            follow.start(bus);refresh=0;
        }
        if(!audio.path.empty() && --refresh<=0){
            refresh=120;started=audio.status(bus)=="active";
        }
        return started;
    }
    void close(){
        retry=0;
        if(!bus)return;
        follow.stop(bus);audio.stop(bus);
        bus=sd_bus_flush_close_unref(bus);started=false;
    }
    ~Receiver(){close();}
};
}
