// Selected authored NGS2 track adapted to transient NGS1 camera output.
// Normal tracking/mode/control state is never replaced by this adapter.
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <cstdio>
#include <string>
#include "ot_camera.h"
#include "ot_camera_track.h"

namespace OtCamera {
static Byte* base=nullptr;
static PairReader readPair=nullptr;
static Logger logMessage=nullptr;
static bool ready=false;
static std::array<OtCameraTrack::Bundle,std::size(OtCameraTrack::bindings)> bundles;
static const OtCameraTrack::Track* track=nullptr;
static OtCameraTrack::Pose initial;
static uint64_t owner=0,rejected=0;
static unsigned samples=0;
static float crowdWeight=1,crowdFrame=0;
struct Pending {bool active=false;uint64_t stamp=0;std::array<Byte,64> normal{};};
static std::array<Pending,2> pending;
struct PublishedGrappleView {
    uint64_t stamp=0,sequence=0,tick=0;
    std::array<Byte,64> output{};
};
static PublishedGrappleView lastGrappleView;
static bool seededGrapplePhase=false;
static float grappleEntryFrames=0;
template<class T>static T& at(Byte* p,size_t n=0){return *reinterpret_cast<T*>(p+n);}
static int indexOf(Byte* view){for(int i=0;i<2;++i)if(view==base+0xc5ae20+i*0xb50)return i;return -1;}
static void restore(unsigned index){auto& p=pending[index];if(p.active){std::memcpy(base+0xc5ae20+index*0xb50+0x80,p.normal.data(),64);p.active=false;}}
static const OtCameraTrack::Bundle* active(PairState& state){
    if(!readPair||!readPair(state)||!state.stamp||!std::isfinite(state.frame)||state.frame<1)return nullptr;
    const auto binding=OtCameraTrack::bindingFor(state.sourceAction);
    if(!binding||(!state.continuous&&state.frame>=binding->endFrame()+1))return nullptr;
    const auto& bundle=bundles[binding-OtCameraTrack::bindings];
    return bundle.count?&bundle:nullptr;
}
static std::array<float,3> local(const std::array<float,3>& world,const PairState& state){
    std::array<float,3> result{};
    for(unsigned axis=0;axis<3;++axis)for(unsigned j=0;j<3;++j)result[axis]+=(world[j]-state.origin[j])*state.basis[axis*4+j];
    return result;
}
static std::array<float,3> world(const std::array<float,3>& point,const PairState& state){
    auto result=state.origin;
    for(unsigned j=0;j<3;++j)for(unsigned axis=0;axis<3;++axis)result[j]+=point[axis]*state.basis[axis*4+j];
    return result;
}
static bool finite(const std::array<float,3>& v){for(float f:v)if(!std::isfinite(f))return false;return true;}
// Host handoff adaptation, not another authored source track. Fade during the
// final16 source frames so the last boundary is already the current native
// view. Keeping the existing ownership interval avoids a stale post-OT lease.
static float smootherStep(float t){
    t=std::clamp(t,0.0f,1.0f);
    return t*t*t*(10.0f+t*(-15.0f+6.0f*t));
}
static float authoredWeight(float frame,unsigned lastFrame=84){
    return 1.0f-smootherStep((frame+16.0f-lastFrame)/16.0f);
}
static bool eligibleView(const Byte* view){
    return view[0xb34]&&view[0xb35]==0&&view[0xb36]==1&&!view[0x9c0];
}
static bool carriesInto(const PairState& state){
    return state.grappleSequence&&state.grappleSequence==lastGrappleView.sequence&&
           state.stamp==lastGrappleView.stamp+1&&state.frame<=2&&
           GetTickCount64()-lastGrappleView.tick<=100;
}
static OtCameraTrack::Pose poseFrom(Byte* output){
    OtCameraTrack::Pose pose;
    for(unsigned j=0;j<3;++j){pose.eye[j]=at<float>(output,j*4);pose.focus[j]=at<float>(output,0x10+j*4);}
    pose.fov=at<float>(output,0x30);pose.roll=at<float>(output,0x34);
    return pose;
}
static void release(){
    if(owner){char line[160];std::snprintf(line,sizeof(line),"OT camera released: samples=%u; native tracking retained.",samples);logMessage(line);owner=0;samples=0;}
}
static bool clearShot(const OtCameraTrack::Track& candidate,const PairState& state,
                      float clearance,const Byte* view,Collision original){
    const unsigned lastFrame=candidate.lastFrame;
    std::array<Byte,0xb50> test{};
    for(unsigned frame:{16u*lastFrame/84,36u*lastFrame/84,74u*lastFrame/84}){
        OtCameraTrack::Pose target;
        if(!candidate.sample(frame,initial,target))return false;
        const auto eye=world(target.eye,state),focus=world(target.focus,state);
        std::memcpy(test.data(),view,test.size());
        for(unsigned j=0;j<3;++j){at<float>(test.data(),0x80+j*4)=eye[j];at<float>(test.data(),0x90+j*4)=focus[j];}
        at<float>(test.data(),0x8c)=at<float>(test.data(),0x9c)=1;test[0xb41]=1;
        original(test.data());
        float changed=0;
        for(unsigned j=0;j<3;++j){float d=at<float>(test.data(),0x80+j*4)-eye[j];changed+=d*d;}
        if(!std::isfinite(changed)||changed>clearance*clearance)return false;
    }
    return true;
}
void initialize(Byte* image,const wchar_t* directory,PairReader reader,Logger logger){
    base=image;readPair=reader;logMessage=logger;
    std::wstring root(directory),ini=root+L"\\Obliteration.ini";
    if(!GetPrivateProfileIntW(L"Combat",L"ExperimentalOtCamera",0,ini.c_str()))return;
    for(unsigned i=0;i<bundles.size();++i) {
        const auto& binding=OtCameraTrack::bindings[i];
        const auto suffix=i==0?std::wstring{}:L"-"+std::to_wstring(binding.action);
        const bool knee=binding.action==1002||binding.action==1004||binding.action==1006;
        const auto stem=knee?L"\\ObliterationCombatData\\knee-grapple":
            binding.resource==821?L"\\ObliterationCombatData\\right-arm-grapple":
            (binding.action==1448||binding.action==1450||binding.action==1452||binding.action==1454||
             binding.action==1456||binding.action==1462||binding.action==1464||
             binding.action==1202||binding.action==1204||binding.action==1470)?L"\\ObliterationCombatData\\lunar-ot":
            (binding.action==1344||binding.action==1346||binding.action==1348||binding.action==1350||
             binding.action==1182||binding.action==1184||binding.action==1352||
             binding.action==1366||binding.action==1368||binding.action==1358||
             binding.action==1360||binding.action==1370)?L"\\ObliterationCombatData\\dual-sword-ot":
            (binding.action==1428||binding.action==1424||
             binding.action==1198||binding.action==1200||binding.action==1438||
             binding.action==1440||binding.action==1430||binding.action==1432||binding.action==1446||binding.action==1426)?L"\\ObliterationCombatData\\flail-ot":
            (binding.action==1472||binding.action==1474||binding.action==1476||binding.action==1478||binding.action==1480||binding.action==1482)?L"\\ObliterationCombatData\\enma-ot":
            L"\\ObliterationCombatData\\dragon-sword-ot";
        const auto path=root+stem+suffix+L".sgc";
        HANDLE f=CreateFileW(path.c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,0,nullptr);
        if(f==INVALID_HANDLE_VALUE)continue;
        LARGE_INTEGER size{};std::vector<Byte> bytes;DWORD read=0;
        bool ok=GetFileSizeEx(f,&size)&&size.QuadPart>=48&&size.QuadPart<=65536;
        if(ok){bytes.resize(static_cast<size_t>(size.QuadPart));ok=ReadFile(f,bytes.data(),static_cast<DWORD>(bytes.size()),&read,nullptr)&&read==bytes.size();}
        CloseHandle(f);
        if(ok&&bundles[i].load(bytes,binding))ready=true;
    }
    logger(ready?"Experimental OT cameras enabled; native camera and collision retained.":"OT cameras disabled: locally converted camera data absent or invalid.");
}
void collision(Byte* view,Collision original){
    if(!ready){original(view);return;}
    int index=indexOf(view);
    if(index!=0){original(view);return;}
    restore(static_cast<unsigned>(index));
    PairState state;
    // Only the primary gameplay view, normal modes and valid current actors.
    // Scripted scenes, menus/scene transitions and every failed ownership check
    // retain the original camera. No pointer from a prior scene is dereferenced.
    if(!eligibleView(view)){
        lastGrappleView={};release();original(view);return;
    }
    const auto bundle=active(state);
    if(!bundle){lastGrappleView={};release();original(view);return;}
    const auto binding=OtCameraTrack::bindingFor(state.sourceAction);
    const auto phaseEnd=[&](unsigned frame){return state.phaseEnd?std::min(frame,state.phaseEnd):frame;};
    if(state.continuous)state.frame=std::min(state.frame,static_cast<float>(phaseEnd(binding->endFrame())-1));
    // At the last source frame the native view is exact.
    // A late first observation cannot acquire a cinematic camera at this edge.
    if(state.frame>=phaseEnd(binding->endFrame())){release();original(view);return;}
    if(state.stamp==rejected){original(view);return;}
    if(owner!=state.stamp){
        seededGrapplePhase=carriesInto(state);
        grappleEntryFrames=0;
        release();owner=state.stamp;samples=0;
        if(seededGrapplePhase){
            // The authored opening tween starts from the last rendered shot.
            initial=poseFrom(lastGrappleView.output.data());
            crowdFrame=1;
        }else{
            crowdWeight=1;crowdFrame=0;
            for(unsigned j=0;j<3;++j){initial.eye[j]=at<float>(view,0x80+j*4);initial.focus[j]=at<float>(view,0x90+j*4);}
            initial.roll=0;initial.fov=0.8726646259971648f; // Native source mode8 initialization:50degrees.
        }
        initial.eye=local(initial.eye,state);initial.focus=local(initial.focus,state);
        if(!finite(initial.eye)||!finite(initial.focus)){rejected=owner;release();original(view);return;}
        track=bundle->select(initial);
        // Inspect the three authored tween endpoints with the original host
        // collision routine before taking ownership. A source-radius-sized
        // correction means this host scene cannot preserve the selected shot.
        // This adapts host collision; it is not the full Sigma2 capsule selector.
        LARGE_INTEGER begin{},end{},frequency{};QueryPerformanceFrequency(&frequency);QueryPerformanceCounter(&begin);
        const auto preferred=track;
        const auto available=[&](const OtCameraTrack::Track* candidate){
            return candidate&&state.frame<phaseEnd(candidate->lastFrame)&&
                clearShot(*candidate,state,bundle->clearance,view,original);
        };
        bool clear=false;
        if(bundle->count==4){
            // Preserve the console order, testing clearance-only alternatives
            // after the facing-specific shots against native host collision.
            track=bundle->selectClear(initial,available);
            clear=track!=nullptr;
        }else clear=available(preferred);
        if(binding->fallback==OtCameraTrack::Binding::NoTrack&&preferred&&
           (!clear||state.shotVisibility)&&bundle->count==2&&
           (binding->resource==826||state.shotVisibility)){
            const auto visibility=[&](const OtCameraTrack::Track& candidate){
                OtCameraTrack::Pose pose;
                return state.shotVisibility&&candidate.sample(static_cast<unsigned>(state.frame),initial,pose)?
                    state.shotVisibility(world(pose.eye,state),world(pose.focus,state)):1.0f;
            };
            const auto alternate=preferred==&bundle->tracks[0]?&bundle->tracks[1]:&bundle->tracks[0];
            if((!clear||visibility(*alternate)>visibility(*preferred)+0.15f)&&
               available(alternate)){
                clear=true;
                track=alternate;
            }
        }
        QueryPerformanceCounter(&end);
        char line[192];std::snprintf(line,sizeof(line),"OT camera preflight: track=%u preferred=%u clear=%u elapsed_ms=%.3f",track?track->sourceTrack:0u,preferred?preferred->sourceTrack:0u,clear?1u:0u,1000.0*(end.QuadPart-begin.QuadPart)/frequency.QuadPart);logMessage(line);
        if(!clear){
            rejected=owner;release();
            if(binding->fallback!=OtCameraTrack::Binding::NoTrack){
                std::snprintf(line,sizeof(line),"OT camera native fallback: source action=%u track=%u.",
                              state.sourceAction,binding->fallback);
                logMessage(line);
            }else logMessage("OT camera retained native view: authored shot blocked in this scene.");
            original(view);return;
        }
        if(seededGrapplePhase){
            for(unsigned channel:{0u,1u}){
                const auto& entry=track->channels[channel].front().header;
                if(entry.op==6)grappleEntryFrames=std::max(grappleEntryFrames,static_cast<float>(entry.duration));
            }
        }
        std::snprintf(line,sizeof(line),"OT camera acquired: source action=%u track=%u last_frame=%u.",state.sourceAction,track->sourceTrack,phaseEnd(track->lastFrame));logMessage(line);
    }
    const unsigned lastFrame=phaseEnd(track->lastFrame);
    if(state.continuous)state.frame=std::min(state.frame,static_cast<float>(lastFrame-1));
    if(state.frame>=lastFrame){rejected=owner;release();original(view);return;}
    OtCameraTrack::Pose pose;
    if(seededGrapplePhase&&state.frame==1)pose=initial;
    else if(!track->sample(static_cast<unsigned>(state.frame),initial,pose)){rejected=state.stamp;release();original(view);return;}
    auto eye=world(pose.eye,state),focus=world(pose.focus,state);
    if(!finite(eye)||!finite(focus)){rejected=state.stamp;release();original(view);return;}
    // Keep the authored lens across adjacent grapple holds.
    float weight=state.continuous?1.0f:authoredWeight(state.frame,lastFrame);
    if(state.shotVisibility){
        const auto target=state.shotVisibility(eye,focus);
        const auto step=std::clamp(state.frame-crowdFrame,0.0f,1.0f);
        if(!crowdFrame)crowdWeight=target;
        else crowdWeight+=std::clamp(target-crowdWeight,-0.055f*step,0.025f*step);
        crowdFrame=state.frame;
        // The carried pose already includes the previous crowd adjustment.
        // Resume the live adjustment over the authored entry tween.
        const float entryWeight=seededGrapplePhase
            ?smootherStep((state.frame-1)/std::max(1.0f,grappleEntryFrames)):1.0f;
        weight=std::min(weight,1+(crowdWeight-1)*entryWeight);
    }
    if(weight<1){
        std::array<float,3> normalEye{},normalFocus{};
        for(unsigned j=0;j<3;++j){normalEye[j]=at<float>(view,0x80+j*4);normalFocus[j]=at<float>(view,0x90+j*4);}
        float normalFov=at<float>(view,0xb0),normalRoll=at<float>(view,0xb4);
        if(!finite(normalEye)||!finite(normalFocus)||!std::isfinite(normalFov)||normalFov<=0||
           !std::isfinite(normalRoll)){rejected=state.stamp;release();original(view);return;}
        for(unsigned j=0;j<3;++j){eye[j]=normalEye[j]+(eye[j]-normalEye[j])*weight;focus[j]=normalFocus[j]+(focus[j]-normalFocus[j])*weight;}
        pose.fov=normalFov+(pose.fov-normalFov)*weight;
        // Follow the shortest angular arc across the roll wrap boundary.
        pose.roll=normalRoll+std::remainder(pose.roll-normalRoll,6.283185307179586f)*weight;
    }
    auto& p=pending[0];std::memcpy(p.normal.data(),view+0x80,64);p.stamp=state.stamp;p.active=true;
    for(unsigned j=0;j<3;++j){at<float>(view,0x80+j*4)=eye[j];at<float>(view,0x90+j*4)=focus[j];}
    at<float>(view,0x8c)=at<float>(view,0x9c)=1;
    at<float>(view,0xb0)=pose.fov;at<float>(view,0xb4)=pose.roll;
    // Use the original scene collision consumer on this transient rendered pose.
    // Its enable bit is scoped to this call and immediately restored.
    Byte collisionEnabled=view[0xb41];view[0xb41]=1;original(view);view[0xb41]=collisionEnabled;
    float distance2=0;
    float correction2=0;
    for(unsigned j=0;j<3;++j){float d=at<float>(view,0x80+j*4)-at<float>(view,0x90+j*4);distance2+=d*d;}
    for(unsigned j=0;j<3;++j){float d=at<float>(view,0x80+j*4)-eye[j];correction2+=d*d;}
    if(!std::isfinite(distance2)||!std::isfinite(correction2)||distance2<0.25f*0.25f||correction2>bundle->clearance*bundle->clearance){
        restore(0);rejected=state.stamp;release();logMessage("OT camera rejected: scene collision leaves no safe camera distance.");original(view);return;
    }
    auto reconcile=reinterpret_cast<void(*)(float*,int)>(base+0x1369d0);
    reconcile(reinterpret_cast<float*>(view+0x80),1);++samples;
}
uint64_t publish(uint32_t index,Publisher original){
    if(!ready||index>=2)return original(index);
    auto& p=pending[index];
    auto view=base+0xc5ae20+index*0xb50;
    PairState state;
    const bool valid=index==0&&(p.active||lastGrappleView.sequence)&&eligibleView(view)&&active(state)&&state.stamp!=rejected;
    const bool crossing=valid&&carriesInto(state);
    if(p.active&&(!valid||!track||
       (state.stamp!=p.stamp&&(!crossing||p.stamp!=lastGrappleView.stamp))||
       (state.stamp==p.stamp&&!state.continuous&&
        (state.frame>=track->lastFrame||(state.phaseEnd&&state.frame>=state.phaseEnd)))))restore(index);
    // A phase can advance between native collision and render publication.
    // Reuse the last collision-checked shot only for the next owned phase.
    if(crossing&&!p.active){
        std::memcpy(p.normal.data(),view+0x80,64);
        std::memcpy(view+0x80,lastGrappleView.output.data(),64);
        p.stamp=lastGrappleView.stamp;p.active=true;
    }
    const bool current=p.active&&valid&&p.stamp==state.stamp&&state.grappleSequence;
    if(current){
        lastGrappleView.stamp=state.stamp;lastGrappleView.sequence=state.grappleSequence;
        lastGrappleView.tick=GetTickCount64();
        std::memcpy(lastGrappleView.output.data(),view+0x80,64);
    }else if(index==0&&!crossing)lastGrappleView={};
    auto result=original(index);
    // The rendering camera holds the published pose. Restore this view's normal
    // output immediately, so cancellation/scene change cannot leave stale data.
    restore(index);return result;
}
}
