#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <utility>
#include <vector>

namespace SamuraiTakeoff {
using Byte=unsigned char;
constexpr unsigned meshCount=2,variantsPerStyle=4,variantCount=2*variantsPerStyle,frameCount=25,instancesPerFrame=16;

struct LocalVertex {
    float position[3];
    uint32_t color;
    uint16_t uv[2];
};
struct Instance {
    uint32_t mesh;
    float matrix[12];
    float opacity;
};
static_assert(sizeof(LocalVertex)==20&&sizeof(Instance)==56);

struct Mesh {
    unsigned width=0,height=0;
    std::vector<LocalVertex> vertices;
    std::vector<uint16_t> indices;
    std::vector<Byte> texture;
};
using Timeline=std::array<std::vector<Instance>,frameCount>;
using Timelines=std::array<Timeline,variantCount>;
struct Pack {
    std::array<Mesh,meshCount> meshes;
    Timelines variants;
    unsigned available=0;
};

struct Reader {
    const std::vector<Byte>& bytes;
    size_t cursor=0;

    bool copy(void* target,size_t size) {
        if(size>bytes.size()-cursor)return false;
        std::memcpy(target,bytes.data()+cursor,size);
        cursor+=size;
        return true;
    }
    template<class T>
    bool read(T& value) {return copy(&value,sizeof(T));}
    template<class T>
    bool read(std::vector<T>& output,unsigned count) {
        if(count>(bytes.size()-cursor)/sizeof(T))return false;
        output.resize(count);
        return count==0||copy(output.data(),sizeof(T)*count);
    }
};

inline bool readTimelines(Reader& reader,Timelines& parsed,unsigned available,bool startsImmediately) {
    for(unsigned index=0;index<available;++index) {
        auto& timeline=parsed[index];
        for(auto& frame:timeline) {
            uint32_t count=0;
            if(!reader.read(count)||count>instancesPerFrame||!reader.read(frame,count))return false;
            for(const auto& item:frame) {
                if(item.mesh>=meshCount||!(item.opacity>0&&item.opacity<=1))return false;
                for(float component:item.matrix)
                    if(!std::isfinite(component)||std::abs(component)>=12)return false;
            }
        }
        if((!startsImmediately&&!timeline.front().empty())||!timeline.back().empty())return false;
    }
    return true;
}

inline bool load(const std::vector<Byte>& bytes,Pack& pack) {
    if(bytes.size()<16||bytes.size()>96*1024)return false;
    const bool legacy=memcmp(bytes.data(),"SGF1",4)==0;
    if(!legacy&&memcmp(bytes.data(),"SGF2",4))return false;
    Reader reader{bytes,4};
    std::array<uint32_t,3> header{};
    const auto available=legacy?variantsPerStyle:variantCount;
    if(!reader.read(header)||header!=std::array<uint32_t,3>{meshCount,available,frameCount})return false;
    Pack parsed;
    constexpr uint32_t layouts[meshCount][5]{{331,98,133,128,32},{332,252,518,64,64}};
    for(unsigned id=0;id<meshCount;++id) {
        auto& mesh=parsed.meshes[id];
        std::array<uint32_t,5> values{};
        if(!reader.read(values)||!std::equal(values.begin(),values.end(),layouts[id]))return false;
        mesh.width=values[3];mesh.height=values[4];
        if(!reader.read(mesh.vertices,values[1])||!reader.read(mesh.indices,values[2])||
           !reader.read(mesh.texture,mesh.width*mesh.height/2))return false;
        for(auto index:mesh.indices)if(index>=mesh.vertices.size())return false;
        for(const auto& vertex:mesh.vertices) {
            for(float value:vertex.position)if(!std::isfinite(value)||std::abs(value)>4)return false;
            for(auto value:vertex.uv)if((value&0x7c00)==0x7c00)return false;
        }
    }
    if(!readTimelines(reader,parsed.variants,available,false))return false;
    if(reader.cursor!=bytes.size())return false;
    parsed.available=available;
    pack=std::move(parsed);
    return true;
}
inline bool loadDistortion(const std::vector<Byte>& bytes,Timelines& output) {
    if(bytes.size()<16||bytes.size()>64*1024||memcmp(bytes.data(),"SGD1",4))return false;
    Reader reader{bytes,4};
    std::array<uint32_t,3> header{};
    if(!reader.read(header)||header!=std::array<uint32_t,3>{meshCount,variantCount,frameCount})return false;
    Timelines parsed;
    if(!readTimelines(reader,parsed,variantCount,true)||reader.cursor!=bytes.size())return false;
    output=std::move(parsed);
    return true;
}
}

