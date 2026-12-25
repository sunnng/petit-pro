#pragma once
#include <cstring>
#include <type_traits>
namespace gm {
// Transient world reads must not translate an IL2CPP exception into a native
// C++ throw. Some manual mappers do not register the image for C++ unwinding.
enum class ManagedReadError { None, MissingMethod, ManagedException, NullValue };
template<class Invoke>
bool ReadManagedObject(void* method,void* object,void** args,void*& result,
    ManagedReadError& error,Invoke invoke) {
    result=nullptr; error=ManagedReadError::None;
    if(!method) { error=ManagedReadError::MissingMethod; return false; }
    void* exception{};
    void* value=invoke(method,object,args,&exception);
    if(exception) { error=ManagedReadError::ManagedException; return false; }
    result=value; return true; // A null reference/void result can be legitimate.
}
template<class T,class Invoke,class Unbox>
bool ReadManagedValue(void* method,void* object,void** args,T& result,
    ManagedReadError& error,Invoke invoke,Unbox unbox) {
    static_assert(std::is_trivially_copyable_v<T>);
    result={}; void* boxed{};
    if(!ReadManagedObject(method,object,args,boxed,error,invoke)) return false;
    void* value=boxed?unbox(boxed):nullptr;
    if(!value) { error=ManagedReadError::NullValue; return false; }
    std::memcpy(&result,value,sizeof(T)); return true;
}
}
