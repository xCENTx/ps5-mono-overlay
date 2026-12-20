#pragma once
#include "shellui_hook_protocol.hpp"
namespace common_fps {
struct ShellUiAccessResult {ShellUiHookBackend backend;int rc;};
template<typename Operation>
ShellUiAccessResult shellui_try_access(ShellUiHookBackend preferred,Operation operation){
 if(preferred==ShellUiHookBackend::Unsupported)preferred=ShellUiHookBackend::PtraceIo;
 int rc=operation(preferred);
 if(!rc)return {preferred,0};
 auto fallback=preferred==ShellUiHookBackend::Mdbg?ShellUiHookBackend::PtraceIo:ShellUiHookBackend::Mdbg;
 return {fallback,operation(fallback)};
}
}
