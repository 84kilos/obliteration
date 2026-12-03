// Original bounded decoder for locally converted, privately owned camera data.
#pragma once
#include <array>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>

namespace OtCameraTrack {
struct CommandHeader {uint32_t op,duration,ease,arity;std::array<float,4> target;};
static_assert(sizeof(CommandHeader)==32);
struct Command {
    CommandHeader header;
    std::array<std::array<float,3>,3> knots{};
};
struct Pose {std::array<float,3> eye{},focus{};float roll=0,fov=0;};
struct Binding {
    unsigned action,sequence,lastFrame;
    std::array<unsigned,2> tracks,masks;
    static constexpr unsigned NoTrack=~0u;
    unsigned resource=826,secondLastFrame=0,fallback=NoTrack;
    std::array<unsigned,2> alternateTracks{NoTrack,NoTrack};
    unsigned trackCount() const {return alternateTracks[0]==NoTrack?2u:4u;}
    unsigned trackAt(unsigned lane) const {return lane<2?tracks[lane]:alternateTracks[lane-2];}
    unsigned maskAt(unsigned lane) const {return lane<2?masks[lane]:15u;}
    unsigned lastFrameFor(unsigned track) const {
        return track==tracks[1]&&secondLastFrame?secondLastFrame:lastFrame;
    }
    unsigned endFrame() const {return std::max(lastFrame,secondLastFrame);}
};
inline constexpr Binding bindings[]{
    {1218,29,84,{72,73},{6,9},826,0,345},
    {1212,27,79,{56,57},{3,12},826,0,343},
    {1286,58,111,{288,289},{3,12},826,0,348},
    {1210,26,86,{48,49},{3,12},826,0,342},
    {1216,28,81,{64,65},{3,12},826,0,344},
    {1178,85,126,{440,439},{3,12},826,0,441},
    {1290,133,86,{672,673},{6,9},826,0,676},
    {1288,57,71,{284,285},{6,9},826,0,347},
    {1214,30,79,{80,81},{6,9},826,0,346},
    {1180,147,71,{732,733},{6,9},826,0,736},
    {1278,58,111,{288,289},{3,12},826,0,348},
    {1280,57,71,{284,285},{6,9},826,0,347},
    {371,5,54,{26,27},{3,12},821},
    {1009,9,84,{46,47},{3,12},821},
    {1008,6,81,{31,32},{3,12},821},
    {1011,10,161,{51,52},{3,12},821,171},
    {1010,7,51,{36,37},{3,12},821},
    {1002,1,97,{0,1},{6,9},821},
    {1004,20,81,{97,98},{3,12},821},
    {1006,22,61,{107,108},{6,9},821},
    {1448,95,66,{479,480},{3,12}},
    {1452,96,76,{484,485},{3,12}},
    {1450,97,80,{489,490},{3,12}},
    {1462,120,65,{608,607},{6,9}},
    {1464,119,112,{602,603},{3,12}},
    {1454,120,59,{608,607},{6,9}},
    {1456,119,109,{602,603},{3,12}},
    {1202,144,59,{722,723},{6,9}},
    {1204,149,55,{740,741},{3,12}},
    {1344,31,56,{88,89},{3,12}},
    {1346,32,76,{94,96},{9,6}},
    {1348,33,71,{102,103},{9,6}},
    {1350,166,91,{779,778},{3,12},826,93},
    {1428,93,56,{469,470},{3,12}},
    {1472,220,81,{939,940},{6,9}},
    {1424,92,100,{464,465},{3,12}},
    {1474,221,117,{942,943},{3,12}},
    {1476,219,168,{936,937},{3,12},826,0,938},
    {1182,86,49,{444,445},{6,9},826,0,448},
    {1184,148,40,{750,751},{3,12},826,0,754},
    {1198,145,63,{717,718},{3,12},826,0,721},
    {1200,206,70,{903,904},{6,9},826,0,907},
    {1352,34,47,{113,112},{9,6},826,0,352},
    {1358,118,110,{597,598},{9,6},826,0,601},
    {1360,117,98,{592,593},{3,12},826,0,596},
    {1366,118,105,{597,598},{9,6},826,0,601},
    {1368,117,90,{592,593},{3,12},826,0,596},
    {1430,122,135,{617,618},{3,12},826,0,621},
    {1432,121,93,{612,613},{9,6},826,0,616},
    {1438,122,99,{617,618},{3,12},826,0,621},
    {1440,121,99,{612,613},{9,6},826,0,616},
    {1426,91,93,{459,460},{3,12},826,0,463,{461,462}},
    {1370,134,70,{677,678},{6,9},826,0,681,{679,680}},
    {1446,139,60,{707,708},{3,12},826,0,711,{709,710}},
    {1470,140,65,{687,688},{3,12},826,0,691,{689,690}},
    {1480,222,81,{945,946},{6,9},826,0,947},
    {1482,267,101,{975,976},{3,12},826,0,977},
    {1478,223,96,{948,949},{3,12},826,0,950},
};
inline const Binding* bindingFor(unsigned action){
    for(const auto& binding:bindings)if(binding.action==action)return &binding;
    return nullptr;
}
struct Track {
    unsigned sourceTrack=0,lastFrame=0;
    std::array<std::vector<Command>,4> channels;
    static uint32_t word(const unsigned char* p){uint32_t v;std::memcpy(&v,p,4);return v;}
    bool load(const std::vector<unsigned char>& data,const Binding& binding=bindings[0]) {
        for(auto& channel:channels)channel.clear();
        if(data.size()<48||data.size()>65536||std::memcmp(data.data(),"SGC1",4))return false;
        const unsigned version=word(data.data()+4);
        if((version!=1&&version!=2)||word(data.data()+8)!=binding.resource||
           word(data.data()+12)!=binding.action||word(data.data()+16)!=binding.sequence||word(data.data()+44))return false;
        const unsigned id=word(data.data()+20);
        bool known=false;
        for(unsigned lane=0;lane<binding.trackCount();++lane)known|=id==binding.trackAt(lane);
        if(!known||word(data.data()+24)!=binding.lastFrameFor(id))return false;
        std::array<std::vector<Command>,4> decoded;
        size_t at=48;
        for(unsigned group=0;group<4;++group){
            unsigned count=word(data.data()+28+4*group),arity=group<2?3:1;
            if(!count||count>128||at+count*32>data.size())return false;
            for(unsigned i=0;i<count;++i){
                Command command{};
                auto& c=command.header;
                if(at+sizeof(c)>data.size())return false;
                std::memcpy(&c,data.data()+at,sizeof(c));
                at+=sizeof(c);
                if(c.arity!=arity)return false;
                if(c.op==3){
                    auto& knots=command.knots;
                    if(version!=2||arity!=3||!c.duration||c.duration>600||c.ease>3||
                       at+sizeof(knots)>data.size())return false;
                    std::memcpy(knots.data(),data.data()+at,sizeof(knots));
                    at+=sizeof(knots);
                    for(const auto& knot:knots)
                        for(float f:knot)if(!std::isfinite(f))return false;
                }
                else if(c.op==6){if(c.duration>600||c.ease>3)return false;}
                else if(c.op==12){if(c.duration>600)return false;}
                else if(c.op!=4095||i+1!=count)return false;
                for(float f:c.target)if(!std::isfinite(f))return false;
                decoded[group].push_back(command);
            }
            if(decoded[group].back().header.op!=4095)return false;
        }
        if(at!=data.size())return false;
        sourceTrack=id;lastFrame=binding.lastFrameFor(id);channels=std::move(decoded);return true;
    }
    bool sample(unsigned frame,const Pose& initial,Pose& result)const {
        if(frame<1||frame>lastFrame)return false;
        std::array<std::array<float,4>,4> values{};
        for(unsigned i=0;i<3;++i){values[0][i]=initial.focus[i];values[1][i]=initial.eye[i];}
        values[2][0]=initial.roll;values[3][0]=initial.fov;
        constexpr float radians=0.01745329251994329577f;
        // Converted scalar command values retain source degrees. Initial pose
        // and public result use native host radians.
        values[2][0]/=radians;values[3][0]/=radians;
        for(unsigned g=0;g<4;++g){
            if(channels[g].empty())return false;
            auto start=values[g];
            const Command* interpolation=nullptr;
            unsigned cursor=0,time=0,denom=1;
            int wait=0;
            bool ended=false;
            for(unsigned f=1;f<=frame;++f){
                unsigned steps=0;
                while(wait<=0&&!ended){
                    if(cursor>=channels[g].size()||++steps>128)return false;
                    const auto& command=channels[g][cursor++];
                    const auto& c=command.header;
                    if(c.op==6||c.op==3){
                        interpolation=&command;
                        start=values[g];
                        time=c.op==6?1:0;
                        denom=c.duration+time;
                    }
                    else if(c.op==12)wait=static_cast<int>(c.duration);
                    else ended=true;
                }
                if(interpolation){
                    const auto& c=interpolation->header;
                    float t=std::min(static_cast<float>(time)/denom,1.0f);
                    float w=c.ease==0?t:c.ease==1?t*t:c.ease==2?1-(1-t)*(1-t):t*t*(3-2*t);
                    if(c.op==3){
                        // The source evaluates four positions at knots 0, 1/3, 2/3 and 1.
                        const float a=w-1.0f/3.0f,b=w-2.0f/3.0f,d=w-1.0f;
                        for(unsigned i=0;i<3;++i){
                            const auto& k=interpolation->knots;
                            values[g][i]=-4.5f*a*b*d*c.target[i]+13.5f*w*b*d*k[0][i]
                                        -13.5f*w*a*d*k[1][i]+4.5f*w*a*b*k[2][i];
                        }
                    }else for(unsigned i=0;i<c.arity;++i)
                        values[g][i]=start[i]+(c.target[i]-start[i])*w;
                    ++time;
                }
                --wait;
            }
        }
        for(unsigned i=0;i<3;++i){result.focus[i]=values[0][i];result.eye[i]=values[1][i];}
        result.roll=values[2][0]*radians;result.fov=values[3][0]*radians;
        return true;
    }
};
// Direction predicate from the source conditional sequence: local view ray
// +Z/front=1, left=2, behind=4, right=8. The owner basis is supplied separately.
inline unsigned facing(const Pose& localPose){
    float x=localPose.focus[0]-localPose.eye[0],z=localPose.focus[2]-localPose.eye[2];
    if(x*x+z*z<0.0001f)return 0; // Keep native camera for a degenerate view ray.
    constexpr float pi=3.14159265358979323846f;
    float angle=pi/2-std::atan2(z,x);
    while(angle>pi)angle-=2*pi;
    while(angle< -pi)angle+=2*pi;
    return angle< -2.3561947f?4:angle< -0.7853982f?8:angle<0.7853982f?1:angle<2.3561947f?2:4;
}
struct Bundle {
    std::array<Track,4> tracks;
    std::array<unsigned,4> masks{};
    unsigned count=0;float clearance=0.3f;
    bool load(const std::vector<unsigned char>& data,const Binding& binding=bindings[0]){
        count=0;
        if(data.size()>=4&&!std::memcmp(data.data(),"SGC1",4)){
            if(binding.action!=bindings[0].action||!tracks[0].load(data,binding))return false;
            masks[0]=15;count=1;return true; // Older locally converted single track.
        }
        if(data.size()<32||data.size()>65536||std::memcmp(data.data(),"SGC2",4)||
           Track::word(data.data()+4)!=1||Track::word(data.data()+8)!=binding.resource||
           Track::word(data.data()+12)!=binding.action||
           Track::word(data.data()+16)!=binding.sequence||Track::word(data.data()+20)!=binding.trackCount()||Track::word(data.data()+24))return false;
        std::memcpy(&clearance,data.data()+28,4);
        if(!std::isfinite(clearance)||clearance<=0||clearance>=1)return false;
        size_t at=32;
        for(unsigned i=0;i<binding.trackCount();++i){
            if(at+8>data.size())return false;
            masks[i]=Track::word(data.data()+at);unsigned n=Track::word(data.data()+at+4);at+=8;
            if(masks[i]!=binding.maskAt(i)||n>data.size()-at)return false;
            std::vector<unsigned char> bytes(data.begin()+at,data.begin()+at+n);
            if(!tracks[i].load(bytes,binding)||tracks[i].sourceTrack!=binding.trackAt(i))return false;
            at+=n;
        }
        if(at!=data.size())return false;
        count=binding.trackCount();return true;
    }
    template<class IsClear>
    const Track* selectClear(const Pose& initial,IsClear clear)const {
        const unsigned direction=facing(initial);
        for(unsigned i=0;i<count;++i)
            if((masks[i]&direction)&&clear(&tracks[i]))return &tracks[i];
        return nullptr;
    }
    const Track* select(const Pose& initial)const {
        return selectClear(initial,[](const Track*){return true;});
    }
};
}
