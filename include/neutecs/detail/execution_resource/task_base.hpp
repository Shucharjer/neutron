#pragma once
#ifndef ATOM_BUILDING_MODULE
    #include <atomic>
#endif

namespace neutecs {

struct _task_base {
    std::atomic<_task_base*> next         = nullptr;
    void (*execute)(_task_base*) noexcept = nullptr;
};

} // namespace neutecs
