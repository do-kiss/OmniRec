#pragma once
#include <stratosphere.hpp>
#include <atomic>

namespace ams::drain {
    // The main thread publishes the completed registry once. Only poll removes
    // entries. The control thread changes generation under the recorder lock.
    inline constinit std::atomic<bool> ready{}, closed{};
    inline constinit std::atomic<unsigned> generation{}, connections{};
    inline constinit bool committed{};
    inline constinit std::atomic<bool> reconnectable{};
    inline void request(bool disable) {
        closed = disable;
        connections = 0;
        ++generation;
    }

    struct Entry {
        sm::ServiceName name;
        os::NativeHandle port;
        void *manager;
        size_t (*count)(void *);
        bool removed;
    };
    inline constinit Entry entries[7]{};
    inline constinit size_t used{};

    template<class T> struct Gate {
        static bool ShouldMitm(const sm::MitmProcessInfo &client) {
            return !closed.load() && T::ShouldMitm(client);
        }
    };
    template<class T, class Manager>
    Result install(Manager &manager, int index, sm::ServiceName name) {
        AMS_ABORT_UNLESS(!ready && used < std::size(entries));
        R_TRY(manager.template RegisterMitmServer<Gate<T>>(index, name));
        Entry entry{name, manager.OmniPort(name), std::addressof(manager),
            [](void *p) { return static_cast<Manager *>(p)->OmniSessionCount(); }, false};
        // vi:u and vi:m share a pool, as do dispdrv and vi:s.
        for (size_t i=0; i<used; ++i)
            if (entries[i].manager == entry.manager) entry.count = nullptr;
        entries[used++] = entry;
        R_SUCCEED();
    }
}
