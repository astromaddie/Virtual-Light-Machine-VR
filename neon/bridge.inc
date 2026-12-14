// The simulator worker owns the PPC context and records one ordered command
// stream per audio block. No detached guest thread or GPU calls on this side.
namespace neon {
void start() {
    auto problem=neon_lite::Load("dash.xex");
    if(!problem.empty())throw std::runtime_error(problem);
    neon_lite::Start(sub_920A5210);
}
int step(nd3d::Frame& out,int preset,const float* bands,uint32_t frame,uint16_t buttons) {
    auto& ctx=*guest;
    auto base=g_base;
    if(frame && preset>=0)Call(sub_924393F8,ctx,base,preset);
    for(int i=0;i<24;++i)StoreFloat(audio_slot+4*i,bands[i]);
    native::Pad controllers[4]{};
    controllers[0].connected=true;
    controllers[0].buttons=buttons;
    native::SetPads(controllers);
    Call(sub_9243B108,ctx,base,pads,0);
    Call(sub_9243A9F8,ctx,base,pads);
    Call(sub_9243AA20,ctx,base,audio_slot);
    Call(sub_9243AA68,ctx,base,frame);
    // The pinned Blades build drives idle stick axes from its own demo
    // sequencer. These include whole-camera and feedback rotation, which I
    // keep. NEON_STILL=1 turns them off for the motion check. Each 116-byte
    // pad record starts here with four signed selector words. Live (-1) and
    // audio (< -1) routes are always left alone.
    static const bool still=[]{auto v=std::getenv("NEON_STILL");return v && *v=='1';}();
    if(still)for(unsigned pad=0;pad<4;pad++)for(unsigned axis=0;axis<4;axis++){
        uint32_t selector=running+0x6BA68+116*pad+4*axis;
        if(int32_t(Load32(selector))>=0)Store32(selector,0xffffffffu);
    }
    Call(sub_9243A998,ctx,base,0);
    std::swap(out,nd3d::Recording());
    out.number=frame;
    nd3d::Recording().Clear();
    nd3d::FrameTaken();
    return int(Load32(running+0x6AB84));
}
}
