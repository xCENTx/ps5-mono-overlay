#pragma once
#include <cstdint>
#include <cstdio>
#include "pbz-fd-bridge.hpp"
#define PBZ_UNLOAD_REQUEST "/data/NightFyreOverlay-v1/runtime/unload-request.bin"
#define PBZ_UNLOAD_UI_ACK "/data/NightFyreOverlay-v1/runtime/unload-ui.bin"
#define PBZ_INSTALLED_HOOK "/data/NightFyreOverlay-v1/runtime/installed-hook.bin"
#define PBZ_EXTERNAL_UNLOAD "/data/NightFyreOverlay-v1/runtime/unload-menu.bin"
namespace pbz_lifecycle {
constexpr uint64_t magic=0x50425a554e4c4431ull;
struct Record {uint64_t magicValue=magic,nonce=0;uint32_t pid=0,flags=0;};
static_assert(sizeof(Record)==24);
template<class T>bool read(const char* path,T& value){
 auto fp=pbz_fopen(path,"rb");if(!fp)return false;
 T temp{};bool ok=std::fread(&temp,1,sizeof temp,fp)==sizeof temp&&std::fgetc(fp)==EOF;
 if(std::fclose(fp))ok=false;if(ok)value=temp;return ok;
}
template<class T>bool write(const char* path,const T& value){
 auto fp=pbz_fopen(path,"wb");if(!fp)return false;
 bool ok=std::fwrite(&value,1,sizeof value,fp)==sizeof value;
 if(std::fflush(fp))ok=false;if(std::fclose(fp))ok=false;return ok;
}
inline bool valid(const Record& r){return r.magicValue==magic&&r.nonce&&r.pid;}
inline bool externalAllowed(const Record& r,uint32_t pid,uint64_t nonce){return valid(r)&&r.flags==1&&r.pid==pid&&r.nonce==nonce;}
inline bool acknowledged(const Record& request,const Record& ack){return valid(request)&&valid(ack)&&ack.pid==request.pid&&ack.nonce==request.nonce&&ack.flags==3;}
}
