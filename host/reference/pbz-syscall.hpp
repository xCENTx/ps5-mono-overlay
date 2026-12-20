#pragma once
#include <cerrno>
#include <cstdint>
#include <fcntl.h>
#include <unistd.h>
#include <cstdio>
#if defined(__FreeBSD__) && defined(__x86_64__)
#include <sys/syscall.h>
#endif
namespace pbz_sys {
inline long decode(long value,bool error){if(error){errno=int(value);return -1;}return value;}
#if defined(__FreeBSD__) && defined(__x86_64__)
// SDK raw stubs leave errno in RAX and set carry on failure. Preserve the
// carry flag before C/C++ code can change it; never interpret errno as an FD.
inline long call4(long number,std::uintptr_t a,std::uintptr_t b,std::uintptr_t c,std::uintptr_t d){
 register std::uintptr_t fourth asm("r10")=d;long value;bool error;
 asm volatile("syscall":"=a"(value),"=@ccc"(error):"a"(number),"D"(a),"S"(b),"d"(c),"r"(fourth):"rcx","r11","memory");
 return decode(value,error);
}
inline int openat(int root,const char* path,int flags,int mode=0){return int(call4(SYS_openat,root,reinterpret_cast<std::uintptr_t>(path),flags,mode));}
inline int renameat(int a,const char* p,int b,const char* q){return int(call4(SYS_renameat,a,reinterpret_cast<std::uintptr_t>(p),b,reinterpret_cast<std::uintptr_t>(q)));}
inline int unlinkat(int root,const char* path,int flags){return int(call4(SYS_unlinkat,root,reinterpret_cast<std::uintptr_t>(path),flags,0));}
#else
inline int openat(int root,const char* path,int flags,int mode=0){return ::openat(root,path,flags,mode);}
inline int renameat(int a,const char* p,int b,const char* q){return ::renameat(a,p,b,q);}
inline int unlinkat(int root,const char* path,int flags){return ::unlinkat(root,path,flags);}
#endif
}
