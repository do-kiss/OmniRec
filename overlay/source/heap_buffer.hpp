#pragma once
#include <cstdlib>
#include <cstdint>
#include <memory>
#include <new>
#include <type_traits>

namespace omnirec {
// The overlay wraps __cxa_throw with abort, including throws inside nothrow new.
// Use the C allocator for fallible scratch storage. No constructors or destructors.
struct FreeBuffer {
    void operator()(void *p) const noexcept { std::free(p); }
};
template<class T> using Buffer=std::unique_ptr<T[],FreeBuffer>;
template<class T> Buffer<T> tryBuffer(size_t count) noexcept {
    static_assert(std::is_trivially_copyable_v<T> && std::is_trivially_destructible_v<T>);
    if(!count || count>SIZE_MAX/sizeof(T)) return {};
    return Buffer<T>(static_cast<T*>(std::malloc(count*sizeof(T))));
}
// Some scratch objects own open SD files. Keep their normal destruction
// semantics without routing an allocation failure through throwing new.
struct DestroyObject {
    template<class T> void operator()(T *p) const noexcept {
        p->~T();
        std::free(p);
    }
};
template<class T> using Object=std::unique_ptr<T,DestroyObject>;
template<class T> Object<T> tryObject() noexcept {
    static_assert(std::is_nothrow_default_constructible_v<T>);
    static_assert(alignof(T)>=alignof(void*));
    void *p=::aligned_alloc(alignof(T),sizeof(T));
    return Object<T>(p?::new(p) T:nullptr);
}
}
