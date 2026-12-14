#pragma once
#include "render.h"
namespace light {
struct Controls {
    enum {Play,Prev,Back,Next,Menu,Center,Grip,Stick,Right,LeftBuzz,RightBuzz,Count};
    bool pressed[Count]{},changed[Count]{};
    float x=0,y=0,rx=0;
    XrActionSet set=XR_NULL_HANDLE;
    XrAction actions[Count]{};
    bool attached=false,reported=false;
    void init(vr_xr_t& xr){
        const char* names[]={"play","previous","back","next","menu","recenter","grip",
            "steer","size","left_buzz","right_buzz"};
        const char* labels[]={"Play or Pause","Previous Effect","Back","Next Effect","Menu",
            "Recentre","Adjust Size","Steer","World Size","Left Haptics","Right Haptics"};
        XrActionSetCreateInfo si{XR_TYPE_ACTION_SET_CREATE_INFO};
        std::strcpy(si.actionSetName,"vlm");
        std::strcpy(si.localizedActionSetName,"Visualiser");
        if(XR_FAILED(xrCreateActionSet(xr.instance,&si,&set)))return;
        for(int i=0;i<Count;i++){
            XrActionCreateInfo info{XR_TYPE_ACTION_CREATE_INFO};
            std::strcpy(info.actionName,names[i]);
            std::strcpy(info.localizedActionName,labels[i]);
            info.actionType=i>=LeftBuzz?XR_ACTION_TYPE_VIBRATION_OUTPUT:
                i>=Stick?XR_ACTION_TYPE_VECTOR2F_INPUT:XR_ACTION_TYPE_BOOLEAN_INPUT;
            if(XR_FAILED(xrCreateAction(set,&info,&actions[i])))return;
        }
        auto suggest=[&](const char* profile,std::array<const char*,Count> paths){
            XrInteractionProfileSuggestedBinding s{XR_TYPE_INTERACTION_PROFILE_SUGGESTED_BINDING};
            if(XR_FAILED(xrStringToPath(xr.instance,profile,&s.interactionProfile)))return;
            XrActionSuggestedBinding bindings[Count]{};
            for(int i=0;i<Count;i++){
                bindings[i].action=actions[i];
                auto path=std::string("/user/hand/")+paths[i];
                if(XR_FAILED(xrStringToPath(xr.instance,path.c_str(),&bindings[i].binding)))return;
            }
            s.suggestedBindings=bindings;s.countSuggestedBindings=Count;
            std::fprintf(stderr,"[vlm] %s bindings %d\n",profile,int(xrSuggestInteractionProfileBindings(xr.instance,&s)));
        };
        if(xr.ext_frame_controller)suggest("/interaction_profiles/valve/frame_controller_valve",{
            "right/input/a/click","right/input/x/click","right/input/b/click","right/input/y/click",
            "right/input/menu/click","left/input/view/click","left/input/squeeze/value",
            "left/input/thumbstick","right/input/thumbstick","left/output/haptic","right/output/haptic"});
        suggest("/interaction_profiles/valve/index_controller",{
            "right/input/a/click","left/input/a/click","right/input/b/click","left/input/b/click",
            "right/input/thumbstick/click","left/input/thumbstick/click","left/input/squeeze/value",
            "left/input/thumbstick","right/input/thumbstick","left/output/haptic","right/output/haptic"});
        suggest("/interaction_profiles/oculus/touch_controller",{
            "right/input/a/click","left/input/x/click","right/input/b/click","left/input/y/click",
            "right/input/thumbstick/click","left/input/thumbstick/click","left/input/squeeze/value",
            "left/input/thumbstick","right/input/thumbstick","left/output/haptic","right/output/haptic"});
        XrSessionActionSetsAttachInfo attach{XR_TYPE_SESSION_ACTION_SETS_ATTACH_INFO};
        attach.countActionSets=1;attach.actionSets=&set;
        attached=XR_SUCCEEDED(xrAttachSessionActionSets(xr.session,&attach));
    }
    void poll(vr_xr_t& xr,bool active){
        std::fill_n(pressed,Count,false);std::fill_n(changed,Count,false);x=y=rx=0;
        if(!active || !attached)return;
        XrActiveActionSet live{set,XR_NULL_PATH};
        XrActionsSyncInfo sync{XR_TYPE_ACTIONS_SYNC_INFO};
        sync.activeActionSets=&live;sync.countActiveActionSets=1;
        if(xrSyncActions(xr.session,&sync)!=XR_SUCCESS)return;
        if(!reported){
            XrPath hand;
            XrInteractionProfileState profile{XR_TYPE_INTERACTION_PROFILE_STATE};
            char name[XR_MAX_PATH_LENGTH]{};uint32_t size;
            if(XR_SUCCEEDED(xrStringToPath(xr.instance,"/user/hand/right",&hand)) &&
               XR_SUCCEEDED(xrGetCurrentInteractionProfile(xr.session,hand,&profile)) && profile.interactionProfile &&
               XR_SUCCEEDED(xrPathToString(xr.instance,profile.interactionProfile,sizeof name,&size,name))){
                std::fprintf(stderr,"[vlm] active input %s\n",name);
                reported=true;
            }
        }
        XrActionStateGetInfo get{XR_TYPE_ACTION_STATE_GET_INFO};
        for(int i=0;i<Stick;i++){
            get.action=actions[i];
            XrActionStateBoolean state{XR_TYPE_ACTION_STATE_BOOLEAN};
            if(XR_SUCCEEDED(xrGetActionStateBoolean(xr.session,&get,&state)) && state.isActive){
                pressed[i]=state.currentState;
                changed[i]=state.changedSinceLastSync && state.currentState;
            }
        }
        get.action=actions[Stick];
        XrActionStateVector2f axis{XR_TYPE_ACTION_STATE_VECTOR2F};
        if(XR_SUCCEEDED(xrGetActionStateVector2f(xr.session,&get,&axis)) && axis.isActive){
            x=axis.currentState.x;y=axis.currentState.y;
        }
        get.action=actions[Right];
        if(XR_SUCCEEDED(xrGetActionStateVector2f(xr.session,&get,&axis)) && axis.isActive)
            rx=axis.currentState.x;
    }
    void pulse(vr_xr_t& xr){
        for(int i:{LeftBuzz,RightBuzz}){
            XrHapticActionInfo info{XR_TYPE_HAPTIC_ACTION_INFO};
            info.action=actions[i];
            XrHapticVibration buzz{XR_TYPE_HAPTIC_VIBRATION};
            buzz.duration=35000000;buzz.amplitude=.36f;
            xrApplyHapticFeedback(xr.session,&info,reinterpret_cast<XrHapticBaseHeader*>(&buzz));
        }
    }
    ~Controls(){if(set)xrDestroyActionSet(set);}
};
}
