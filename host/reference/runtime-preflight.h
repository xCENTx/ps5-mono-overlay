#pragma once
#include <cstdio>
#include <cerrno>
#include <cstring>
#include <initializer_list>
#include <unistd.h>
#include <sys/stat.h>
#include "pbz-paths.h"
inline bool pbz_prepare_data_folders(){
 // Establish the shared frameworks parent without changing an existing
 // directory's permissions: other NightFyre libraries may live there.
 if(mkdir(NF_FRAMEWORKS_DIR,0755)&&errno!=EEXIST){
  std::printf("NightFyre mkdir path=%s errno=%d\n",NF_FRAMEWORKS_DIR,errno);return false;
 }
 struct stat parent{};
 if(lstat(NF_FRAMEWORKS_DIR,&parent)||!S_ISDIR(parent.st_mode)){
  std::printf("NightFyre expected directory path=%s errno=%d\n",NF_FRAMEWORKS_DIR,errno);return false;
 }
 for(const char *path:{PBZ_DATA_DIR,PBZ_LOG_DIR,PBZ_RUNTIME_DIR,PBZ_ASSET_DIR}){
  if(mkdir(path,0777)&&errno!=EEXIST){std::printf("PBZ mkdir path=%s errno=%d\n",path,errno);return false;}
  struct stat info{};
  if(lstat(path,&info)||!S_ISDIR(info.st_mode)){std::printf("PBZ expected directory path=%s errno=%d\n",path,errno);return false;}
  if(chmod(path,0777)){std::printf("PBZ directory access path=%s errno=%d\n",path,errno);return false;}
 }
 return true;
}
// Only our two temporary probe paths are created or removed.
inline bool pbz_runtime_preflight(const char *temporary=PBZ_RUNTIME_DIR "/preflight.tmp",
                                  const char *published=PBZ_RUNTIME_DIR "/preflight.bin"){
 const char message[]="PBZ private runtime IO check";
 FILE *fp=std::fopen(temporary,"wb");
 if(!fp){std::printf("PBZ preflight open path=%s errno=%d\n",temporary,errno);return false;}
 bool ok=std::fwrite(message,1,sizeof message,fp)==sizeof message;
 int write_error=ok?0:errno;
 if(std::fflush(fp)){ok=false;write_error=errno;}
 if(std::fclose(fp)){ok=false;write_error=errno;}
 if(!ok){std::printf("PBZ preflight write/close path=%s errno=%d\n",temporary,write_error);unlink(temporary);return false;}
 if(std::rename(temporary,published)){std::printf("PBZ preflight rename path=%s errno=%d\n",published,errno);unlink(temporary);return false;}
 char readback[sizeof message]{};fp=std::fopen(published,"rb");
 ok=fp&&std::fread(readback,1,sizeof readback,fp)==sizeof readback&&!std::memcmp(message,readback,sizeof message);
 if(fp&&std::fclose(fp))ok=false;
 if(unlink(published)){std::printf("PBZ preflight cleanup path=%s errno=%d\n",published,errno);ok=false;}
 std::printf("PBZ private runtime IO preflight=%s\n",ok?"verified":"failed");return ok;
}
