// IWYU pragma: private, include <neutecs/execution_resource.hpp>
#pragma once
#ifndef ATOM_BUILDING_MODULE
    #include <algorithm>
    #include <array>
    #include <atomic>
    #include <bit>
    #include <concepts>
    #include <cstddef>
    #include <cstdint>
    #include <exception>
    #include <fstream>
    #include <memory>
    #include <new>
    #include <stdexcept>
    #include <string>
    #include <thread>
    #include <tuple>
    #include <type_traits>
    #include <utility>
    #include <vector>

    #ifdef _WIN32
        #ifndef NOMINMAX
            #define NOMINMAX
        #endif
        #ifndef WIN32_LEAN_AND_MEAN
            #define WIN32_LEAN_AND_MEAN
        #endif
        #include <windows.h>
    #elif defined(__linux) || defined(__linux__)
        #include <pthread.h>
    #endif
#endif
#include "neutecs/detail/execution/core.hpp" // IWYU pragma: keep
#include "neutecs/detail/execution_resource/affinity.hpp"
#include "neutecs/detail/execution_resource/task_base.hpp"
#include "neutecs/detail/lockfree/hardware_destructive_interference_size.hpp"
#include "neutecs/detail/lockfree/intrusive_lifo_queue.hpp"
#include "neutecs/detail/lockfree/intrusive_mpsc_queue.hpp"
#include "neutecs/detail/parallel/cpu_relax.hpp"
#include "neutecs/detail/utility/completion_guard.hpp"
#include "neutecs/detail/utility/forward_like.hpp"
#include "neutecs/detail/utility/macros.hpp"

namespace neutecs {

/*! @cond TURN_OFF_DOXYGEN */
namespace _hybrid_pool {

template <typename Sig, typename List>
struct _sig_contains : std::false_type {};

template <typename Sig, typename... Sigs>
struct _sig_contains<Sig, execution::completion_signatures<Sigs...>> :
    std::bool_constant<(std::same_as<Sig, Sigs> || ...)> {};

template <typename Acc, typename... Rest>
struct _unique_sigs {
    using type = Acc;
};

template <typename... AccSigs, typename First, typename... Rest>
struct _unique_sigs<
    execution::completion_signatures<AccSigs...>, First, Rest...> {
    using next_acc = std::conditional_t<
        _sig_contains<
            First, execution::completion_signatures<AccSigs...>>::value,
        execution::completion_signatures<AccSigs...>,
        execution::completion_signatures<AccSigs..., First>>;
    using type = _unique_sigs<next_acc, Rest...>::type;
};

template <typename Sig>
struct _decay_value_sig {
    using type = Sig;
};

template <typename... Args>
struct _decay_value_sig<execution::set_value_t(Args...)> {
    using type = execution::set_value_t(std::decay_t<Args>...);
};

template <typename ChildSigs>
struct _bulk_completion_sigs;

template <typename... Sigs>
struct _bulk_completion_sigs<execution::completion_signatures<Sigs...>> {
    using type = _unique_sigs<
        execution::completion_signatures<>,
        typename _decay_value_sig<Sigs>::type...,
        execution::set_error_t(std::exception_ptr)>::type;
};

template <typename ChildSigs>
struct _value_storage_traits {
    static constexpr std::size_t size  = 1;
    static constexpr std::size_t align = 1;
};

template <typename Sig>
struct _sig_storage_traits {
    static constexpr std::size_t size  = 1;
    static constexpr std::size_t align = 1;
};

template <typename... Args>
struct _sig_storage_traits<execution::set_value_t(Args...)> {
    using tuple_t                      = std::tuple<std::decay_t<Args>...>;
    static constexpr std::size_t size  = sizeof(tuple_t);
    static constexpr std::size_t align = alignof(tuple_t);
};

template <typename... Sigs>
struct _value_storage_traits<execution::completion_signatures<Sigs...>> {
    static constexpr std::size_t size =
        std::max({ std::size_t{ 1 }, _sig_storage_traits<Sigs>::size... });
    static constexpr std::size_t align =
        std::max({ std::size_t{ 1 }, _sig_storage_traits<Sigs>::align... });
};

template <typename Pol>
constexpr auto _unwrap_policy(const Pol& pol) noexcept -> decltype(auto) {
    if constexpr (requires { pol.__get(); }) {
        return pol.__get();
    } else {
        return pol;
    }
}

template <typename Pol>
constexpr bool _is_parallel_policy() noexcept {
    using policy_t = std::remove_cvref_t<Pol>;
    return std::same_as<policy_t, execution::parallel_policy> ||
           std::same_as<policy_t, execution::parallel_unsequenced_policy>;
}

template <typename Tag>
consteval bool _is_bulk_tag() noexcept {
    if constexpr (std::same_as<Tag, execution::bulk_t>) {
        return true;
    }

    // NOLINTNEXTLINE, linter bug
    if constexpr (requires { typename execution::bulk_chunked_t; }) {
        if constexpr (std::same_as<Tag, execution::bulk_chunked_t>) {
            return true;
        }
    }

    // NOLINTNEXTLINE, linter bug
    if constexpr (requires { typename execution::bulk_unchunked_t; }) {
        if constexpr (std::same_as<Tag, execution::bulk_unchunked_t>) {
            return true;
        }
    }
    return false;
}

template <typename Tag>
consteval bool _is_bulk_chunked_tag() noexcept {
    // NOLINTNEXTLINE, linter bug
    if constexpr (requires { typename execution::bulk_chunked_t; }) {
        return std::same_as<Tag, execution::bulk_chunked_t>;
    }
    return false;
}

template <typename Sender>
concept _bulk_sender_expr = execution::sender<Sender> && requires {
    typename execution::tag_of_t<Sender>;
} && _is_bulk_tag<execution::tag_of_t<Sender>>();

template <std::integral Shape>
constexpr auto _even_share(
    Shape total_items, std::uint32_t rank, std::uint32_t agents) noexcept
    -> std::pair<Shape, Shape> {
    ATOM_ASSERT(total_items >= 0);
    ATOM_ASSERT(agents > 0);
    using unsigned_t      = std::make_unsigned_t<Shape>;
    const auto total      = static_cast<unsigned_t>(total_items);
    const auto count      = static_cast<unsigned_t>(agents);
    const auto idx        = static_cast<unsigned_t>(rank);
    const auto avg        = total / count;
    const auto big_shares = total % count;
    const auto big_share  = avg + 1;
    const bool is_big     = idx < big_shares;
    const auto begin =
        is_big ? (big_share * idx)
               : ((big_share * big_shares) + ((idx - big_shares) * avg));
    const auto end = begin + (is_big ? big_share : avg);
    return { static_cast<Shape>(begin), static_cast<Shape>(end) };
}

struct _topology_info {
    std::vector<std::uint32_t> cores;
    std::uint32_t num_p_cores = 0;
};

inline constexpr std::uint32_t decimal_base = 10;

#if defined(__linux) || defined(__linux__)

inline auto _read_sysfs_text(const std::string& path) -> std::string {
    std::ifstream file(path);
    if (!file.is_open()) {
        return {};
    }
    std::string content;
    std::getline(file, content);
    return content;
}

inline auto _parse_cpu_list(const std::string& text)
    -> std::vector<std::uint32_t> {
    std::vector<std::uint32_t> cpus;
    std::size_t pos = 0;
    while (pos < text.size()) {
        while (pos < text.size() &&
               (text[pos] == ',' || text[pos] == ' ' || text[pos] == '\n' ||
                text[pos] == '\r' || text[pos] == '\t')) {
            ++pos;
        }
        if (pos >= text.size()) {
            break;
        }
        std::uint32_t start = 0;
        bool has_digit      = false;
        while (pos < text.size() && text[pos] >= '0' && text[pos] <= '9') {
            start     = (start * decimal_base) +
                        static_cast<std::uint32_t>(text[pos] - '0');
            has_digit = true;
            ++pos;
        }
        if (!has_digit) {
            break;
        }
        std::uint32_t end = start;
        if (pos < text.size() && text[pos] == '-') {
            ++pos;
            end          = 0;
            bool has_end = false;
            while (pos < text.size() && text[pos] >= '0' && text[pos] <= '9') {
                end     = (end * decimal_base) +
                          static_cast<std::uint32_t>(text[pos] - '0');
                has_end = true;
                ++pos;
            }
            if (!has_end || end < start) {
                end = start;
            }
        }
        for (std::uint32_t cpu = start; cpu <= end; ++cpu) {
            cpus.push_back(cpu);
        }
    }
    return cpus;
}

inline auto _read_sysfs_uint(const std::string& path, std::uint32_t& out)
    -> bool {
    const std::string text = _read_sysfs_text(path);
    if (text.empty()) {
        return false;
    }
    std::uint32_t value = 0;
    bool has_digit      = false;
    for (char ch : text) {
        if (ch >= '0' && ch <= '9') {
            value =
                (value * decimal_base) + static_cast<std::uint32_t>(ch - '0');
            has_digit = true;
        } else if (has_digit) {
            break;
        }
    }
    if (!has_digit) {
        return false;
    }
    out = value;
    return true;
}

inline auto _linux_physical_key(std::uint32_t cpu) -> std::uint64_t {
    const std::string base =
        "/sys/devices/system/cpu/cpu" + std::to_string(cpu) + "/topology/";
    auto siblings =
        _parse_cpu_list(_read_sysfs_text(base + "thread_siblings_list"));
    if (siblings.empty()) {
        siblings = _parse_cpu_list(_read_sysfs_text(base + "core_cpus_list"));
    }
    if (!siblings.empty()) {
        return *std::ranges::min_element(siblings);
    }
    std::uint32_t pkg_id  = 0;
    std::uint32_t core_id = cpu;
    if (_read_sysfs_uint(base + "core_id", core_id)) {
        (void)_read_sysfs_uint(base + "physical_package_id", pkg_id);
        return (static_cast<std::uint64_t>(pkg_id) << 32U) | core_id;
    }
    return cpu;
}

inline auto _detect_linux_physical_cores(std::uint32_t concurrency)
    -> std::vector<std::uint32_t> {
    std::vector<std::uint32_t> online =
        _parse_cpu_list(_read_sysfs_text("/sys/devices/system/cpu/online"));
    if (online.empty()) {
        online.reserve(concurrency);
        for (std::uint32_t i = 0; i < concurrency; ++i) {
            online.push_back(i);
        }
    }

    cpu_set_t allowed_set;
    CPU_ZERO(&allowed_set);
    const bool has_allowed =
        pthread_getaffinity_np(
            pthread_self(), sizeof(cpu_set_t), &allowed_set) == 0;

    std::vector<std::uint32_t> physical_reps;
    std::vector<std::uint64_t> seen_keys;
    physical_reps.reserve(online.size());
    seen_keys.reserve(online.size());

    for (std::uint32_t cpu : online) {
        if (cpu >= concurrency) {
            continue;
        }
        if (has_allowed && cpu < CPU_SETSIZE && !CPU_ISSET(cpu, &allowed_set)) {
            continue;
        }
        const std::uint64_t key = _linux_physical_key(cpu);
        if (std::ranges::find(seen_keys, key) == seen_keys.end()) {
            seen_keys.push_back(key);
            physical_reps.push_back(cpu);
        }
    }
    return physical_reps;
}

inline auto _classify_linux_cores(std::vector<std::uint32_t> physical_reps)
    -> _topology_info {
    _topology_info info;
    std::vector<std::uint32_t> p_cores;
    std::vector<std::uint32_t> e_cores;

    const auto pmu_p =
        _parse_cpu_list(_read_sysfs_text("/sys/devices/cpu_core/cpus"));
    const auto pmu_e =
        _parse_cpu_list(_read_sysfs_text("/sys/devices/cpu_atom/cpus"));

    if (!pmu_p.empty() && !pmu_e.empty()) {
        for (std::uint32_t cpu : physical_reps) {
            if (std::ranges::find(pmu_e, cpu) != pmu_e.end()) {
                e_cores.push_back(cpu);
            } else {
                p_cores.push_back(cpu);
            }
        }
        if (p_cores.empty()) {
            p_cores = std::move(e_cores);
            e_cores.clear();
        }
        info.num_p_cores = static_cast<std::uint32_t>(p_cores.size());
        info.cores.reserve(p_cores.size() + e_cores.size());
        info.cores.insert(info.cores.end(), p_cores.begin(), p_cores.end());
        info.cores.insert(info.cores.end(), e_cores.begin(), e_cores.end());
        return info;
    }

    std::vector<std::uint32_t> caps;
    caps.reserve(physical_reps.size());
    bool all_have_cap     = true;
    std::uint32_t min_cap = ~std::uint32_t{ 0 };
    std::uint32_t max_cap = 0;

    for (std::uint32_t cpu : physical_reps) {
        std::uint32_t cap          = 0;
        const std::string cap_path = "/sys/devices/system/cpu/cpu" +
                                     std::to_string(cpu) + "/cpu_capacity";
        if (!_read_sysfs_uint(cap_path, cap)) {
            all_have_cap = false;
            break;
        }
        min_cap = std::min(min_cap, cap);
        max_cap = std::max(max_cap, cap);
        caps.push_back(cap);
    }

    if (all_have_cap && min_cap < max_cap) {
        for (std::size_t i = 0; i < physical_reps.size(); ++i) {
            if (caps[i] == min_cap) {
                e_cores.push_back(physical_reps[i]);
            } else {
                p_cores.push_back(physical_reps[i]);
            }
        }
    } else {
        p_cores = std::move(physical_reps);
    }

    info.num_p_cores = static_cast<std::uint32_t>(p_cores.size());
    if (info.num_p_cores == 0) {
        p_cores = std::move(e_cores);
        e_cores.clear();
        info.num_p_cores = static_cast<std::uint32_t>(p_cores.size());
    }
    info.cores.reserve(p_cores.size() + e_cores.size());
    info.cores.insert(info.cores.end(), p_cores.begin(), p_cores.end());
    info.cores.insert(info.cores.end(), e_cores.begin(), e_cores.end());
    return info;
}

#endif

#ifdef _WIN32

inline auto
    _detect_windows_topology(std::uint32_t concurrency, _topology_info& info)
        -> bool {
    DWORD length = 0;
    GetLogicalProcessorInformationEx(RelationProcessorCore, nullptr, &length);
    if (length == 0) {
        return false;
    }

    std::vector<std::byte> buffer(length);
    auto* raw = reinterpret_cast<PSYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX>(
        buffer.data());
    if (GetLogicalProcessorInformationEx(RelationProcessorCore, raw, &length) ==
        FALSE) {
        return false;
    }

    struct _win_core {
        std::uint32_t logical;
        BYTE efficiency_class;
    };
    std::vector<_win_core> detected;
    constexpr BYTE max_byte = ~BYTE{ 0 };
    BYTE min_eff            = max_byte;
    BYTE max_eff            = 0;

    DWORD offset = 0;
    while (offset < length) {
        auto* entry =
            reinterpret_cast<PSYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX>(
                buffer.data() + offset);
        if (entry->Relationship == RelationProcessorCore &&
            entry->Processor.GroupCount > 0) {
            const auto& group_mask = entry->Processor.GroupMask[0];
            if (group_mask.Group == 0 && group_mask.Mask != 0) {
                const auto logical =
                    static_cast<std::uint32_t>(std::countr_zero(
                        static_cast<std::uint64_t>(group_mask.Mask)));
                if (logical < concurrency) {
                    const BYTE eff = entry->Processor.EfficiencyClass;
                    min_eff        = std::min(min_eff, eff);
                    max_eff        = std::max(max_eff, eff);
                    detected.push_back({ logical, eff });
                }
            }
        }
        if (entry->Size == 0) {
            break;
        }
        offset += entry->Size;
    }

    if (detected.empty()) {
        return false;
    }

    std::vector<std::uint32_t> p_cores;
    std::vector<std::uint32_t> e_cores;
    for (const auto& core : detected) {
        if (min_eff < max_eff && core.efficiency_class == min_eff) {
            e_cores.push_back(core.logical);
        } else {
            p_cores.push_back(core.logical);
        }
    }
    if (p_cores.empty()) {
        p_cores = std::move(e_cores);
        e_cores.clear();
    }
    std::ranges::sort(p_cores);
    std::ranges::sort(e_cores);
    info.num_p_cores = static_cast<std::uint32_t>(p_cores.size());
    info.cores.reserve(p_cores.size() + e_cores.size());
    info.cores.insert(info.cores.end(), p_cores.begin(), p_cores.end());
    info.cores.insert(info.cores.end(), e_cores.begin(), e_cores.end());
    return true;
}

#endif

inline auto _detect_topology() -> _topology_info {
    _topology_info info;

    std::uint32_t concurrency = std::thread::hardware_concurrency();
    if (concurrency == 0) {
        concurrency = 1;
    }

#ifdef _WIN32
    if (_detect_windows_topology(concurrency, info)) {
        return info;
    }
#elif defined(__linux) || defined(__linux__)
    auto physical_reps = _detect_linux_physical_cores(concurrency);
    if (!physical_reps.empty()) {
        return _classify_linux_cores(std::move(physical_reps));
    }
#endif

    info.cores.reserve(concurrency);
    for (std::uint32_t i = 0; i < concurrency; ++i) {
        info.cores.push_back(i);
    }
    info.num_p_cores = concurrency;
    return info;
}

} // namespace _hybrid_pool
/*! @endcond */

/**
 * @brief A P/E-core-aware thread pool with one pinned worker per physical core.
 *
 * SMT siblings are collapsed so that every worker owns a distinct physical
 * core. P-core representatives are stored first in @c [0, num_p_cores()),
 * followed by E-core representatives in @c [num_p_cores(), total_cores()).
 * Each worker is bound to its assigned physical core before the constructor
 * returns; a binding failure causes construction to throw.
 *
 * Each worker owns an intrusive MPSC local queue, and the pool maintains
 * global intrusive LIFO queues for P-core, E-core, and unspecified tasks.
 * Idle cores are tracked in O(1) lock-free LIFO stacks for cache-warm core
 * reuse. Enqueueing first pops an idle worker matching the requested core type
 * and pushes directly to its local queue; if all matching workers are busy,
 * the task enters the corresponding global LIFO queue. When no E cores are
 * present, @c core_type::any and @c core_type::efficiency dispatch identically
 * to @c core_type::performance. Workers continuously poll their local queue,
 * their core-type global queue, and (when E cores exist) the global
 * unspecified queue in order for low dispatch latency.
 *
 * The scheduler models the sender/receiver protocol and customizes @c bulk,
 * @c bulk_chunked, and @c bulk_unchunked through its completion domain.
 * Destroying the pool drains accepted work.
 */
ATOM_EXPORT class hybrid_thread_pool {
    static constexpr std::uint32_t ncore     = ~std::uint32_t{ 0 };
    static constexpr std::uint32_t tag_shift = 32U;

    static auto _get_topology() -> const _hybrid_pool::_topology_info& {
        static const _hybrid_pool::_topology_info topology =
            _hybrid_pool::_detect_topology();
        return topology;
    }

    static auto _get_cores() -> const std::vector<std::uint32_t>& {
        return _get_topology().cores;
    }

    static auto _get_num_p_cores() -> std::uint32_t {
        return _get_topology().num_p_cores;
    }

    struct alignas(hdi_size) _idle_stack {
        // Upper 32 bits: monotonic ABA tag; lower 32 bits: core index or ncore.
        std::atomic<std::uint64_t> head{ ncore };
    };

    struct alignas(hdi_size) _worker_context {
        intrusive_mpsc_queue<&_task_base::next> queue;
        std::atomic<std::uint32_t> next_idle{ ncore };
        std::atomic<bool> in_idle_stack{ false };
        std::atomic<bool> busy{ false };
    };

public:
    /// @brief The kind of physical core a scheduler targets.
    enum class core_type : std::uint8_t {
        any,
        performance,
        efficiency,
    };

    class _scheduler;
    class _domain;

    template <typename Child, typename Shape, typename Fun, bool Chunked>
    class _bulk_sender;

    template <typename Receiver>
    class _op_state : public _task_base {
    public:
        using operation_state_concept = execution::operation_state_tag;

        template <typename R>
        _op_state(
            hybrid_thread_pool* pool, core_type type,
            R&& receiver) noexcept(std::is_nothrow_constructible_v<Receiver, R>)
            : _task_base{ nullptr, &_op_state::_execute_fn }, pool_(pool),
              type_(type), receiver_(std::forward<R>(receiver)) {}

        _op_state(const _op_state&)            = delete;
        _op_state& operator=(const _op_state&) = delete;
        _op_state(_op_state&&)                 = delete;
        _op_state& operator=(_op_state&&)      = delete;
        ~_op_state()                           = default;

        void start() & noexcept {
            const auto token =
                execution::get_stop_token(execution::get_env(receiver_));
            if constexpr (!execution::unstoppable_token<decltype(token)>) {
                if (token.stop_requested()) {
                    execution::set_stopped(std::move(receiver_));
                    return;
                }
            }

            if (!pool_->_enqueue(this, type_)) [[unlikely]] {
                execution::set_error(
                    std::move(receiver_),
                    std::make_exception_ptr(
                        std::runtime_error(
                            "hybrid_thread_pool is not running")));
            }
        }

    private:
        static void _execute_fn(_task_base* task) noexcept {
            auto& self = *static_cast<_op_state*>(task);
            const auto token =
                execution::get_stop_token(execution::get_env(self.receiver_));
            if constexpr (execution::unstoppable_token<decltype(token)>) {
                execution::set_value(std::move(self.receiver_));
            } else {
                if (token.stop_requested()) {
                    execution::set_stopped(std::move(self.receiver_));
                } else {
                    execution::set_value(std::move(self.receiver_));
                }
            }
        }

        hybrid_thread_pool* pool_;
        core_type type_;
        ATOM_NO_UNIQUE_ADDR Receiver receiver_;
    };

    class _env {
    public:
        constexpr _env(hybrid_thread_pool* pool, core_type kind) noexcept
            : pool_(pool), type_(kind) {}

        template <typename Tag, typename... Env>
        ATOM_ATTRS(ATOM_NODISCARD)
        constexpr auto query(
            execution::get_completion_scheduler_t<Tag>,
            const Env&...) const noexcept -> _scheduler;

        template <typename Tag, typename... Env>
        ATOM_ATTRS(ATOM_NODISCARD)
        constexpr auto query(
            execution::get_completion_domain_t<Tag>,
            const Env&...) const noexcept -> _domain;

        template <typename... Env>
        ATOM_ATTRS(ATOM_NODISCARD)
        constexpr auto query(
            execution::get_domain_t, const Env&...) const noexcept -> _domain;

    private:
        hybrid_thread_pool* pool_;
        core_type type_;
    };

    class _sender {
    public:
        using sender_concept        = execution::sender_tag;
        using completion_signatures = execution::completion_signatures<
            execution::set_value_t(),
            execution::set_error_t(std::exception_ptr),
            execution::set_stopped_t()>;

        template <typename Env>
        ATOM_ATTRS(ATOM_NODISCARD)
        auto get_completion_signatures(Env&&) const noexcept
            -> completion_signatures {
            return {};
        }

        template <typename Self, typename... Env>
        static consteval auto get_completion_signatures() noexcept
            -> completion_signatures {
            return {};
        }

        ATOM_ATTRS(ATOM_NODISCARD)
        constexpr auto get_env() const noexcept -> _env {
            return { pool_, type_ };
        }

        template <execution::receiver Receiver>
        ATOM_ATTRS(ATOM_NODISCARD)
        auto connect(Receiver&& receiver) const noexcept(
            std::is_nothrow_constructible_v<std::decay_t<Receiver>, Receiver>)
            -> _op_state<std::decay_t<Receiver>> {
            return _op_state<std::decay_t<Receiver>>(
                pool_, type_, std::forward<Receiver>(receiver));
        }

    private:
        friend class hybrid_thread_pool;
        friend class _scheduler;

        constexpr _sender(hybrid_thread_pool* pool, core_type kind) noexcept
            : pool_(pool), type_(kind) {}

        hybrid_thread_pool* pool_;
        core_type type_;
    };

    template <typename ChildEnv>
    class _bulk_env {
    public:
        constexpr _bulk_env(
            hybrid_thread_pool* pool, core_type kind,
            ChildEnv child_env) noexcept
            : pool_(pool), type_(kind), child_env_(std::move(child_env)) {}

        template <typename... Env>
        ATOM_ATTRS(ATOM_NODISCARD)
        constexpr auto query(
            execution::get_completion_scheduler_t<execution::set_value_t>,
            const Env&...) const noexcept -> _scheduler;

        template <typename... Env>
        ATOM_ATTRS(ATOM_NODISCARD)
        constexpr auto query(
            execution::get_completion_domain_t<execution::set_value_t>,
            const Env&...) const noexcept -> _domain;

        template <typename... Env>
        ATOM_ATTRS(ATOM_NODISCARD)
        constexpr auto query(
            execution::get_domain_t, const Env&...) const noexcept -> _domain;

        template <typename Query, typename... Args>
        requires(
            !std::same_as<
                Query, execution::get_completion_scheduler_t<
                           execution::set_value_t>> &&
            !std::same_as<
                Query,
                execution::get_completion_domain_t<execution::set_value_t>> &&
            !std::same_as<Query, execution::get_domain_t> &&
            requires(const ChildEnv& env, Query q, Args&&... args) {
                env.query(q, std::forward<Args>(args)...);
            })
        ATOM_ATTRS(ATOM_NODISCARD)
        auto query(Query q, Args&&... args) const
            noexcept(noexcept(child_env_.query(q, std::forward<Args>(args)...)))
                -> decltype(auto) {
            return child_env_.query(q, std::forward<Args>(args)...);
        }

    private:
        hybrid_thread_pool* pool_;
        core_type type_;
        ATOM_NO_UNIQUE_ADDR ChildEnv child_env_;
    };

    template <
        typename Child, typename Shape, typename Fun, bool Chunked,
        typename Receiver>
    class _bulk_op_state {
        using _child_sigs_t = execution::completion_signatures_of_t<
            Child, execution::env_of_t<Receiver>>;
        using _storage_traits =
            _hybrid_pool::_value_storage_traits<_child_sigs_t>;

        static constexpr std::uint32_t inline_task_cap       = 31U;
        static constexpr std::uint32_t dynamic_chunk_factor  = 4U;
        static constexpr std::uint32_t dynamic_min_per_agent = 64U;

        struct _bulk_task : _task_base {
            _bulk_op_state* state = nullptr;

            _bulk_task() noexcept
                : _task_base{ nullptr, &_bulk_task::run_fn } {}

            static void run_fn(_task_base* base) noexcept {
                auto* task = static_cast<_bulk_task*>(base);
                task->state->run_chunk_(task->state);
            }
        };

        struct _child_receiver {
            using receiver_concept = execution::receiver_tag;

            _bulk_op_state* op;

            ATOM_ATTRS(ATOM_NODISCARD)
            auto get_env() const noexcept -> execution::env_of_t<Receiver> {
                return execution::get_env(op->receiver_);
            }

            template <typename... Args>
            void set_value(Args&&... args) && noexcept {
                op->_on_child_value(std::forward<Args>(args)...);
            }

            template <typename Error>
            void set_error(Error&& err) && noexcept {
                execution::set_error(
                    std::move(op->receiver_), std::forward<Error>(err));
            }

            void set_stopped() && noexcept {
                execution::set_stopped(std::move(op->receiver_));
            }
        };

        using _child_op_t = execution::connect_result_t<Child, _child_receiver>;

    public:
        using operation_state_concept = execution::operation_state_tag;

        template <typename C, typename F, typename R>
        _bulk_op_state(
            hybrid_thread_pool* pool, core_type kind, Shape shape, F&& fun,
            bool parallelize, C&& child, R&& receiver)
            : pool_(pool), type_(kind), shape_(shape),
              fun_(std::forward<F>(fun)), parallelize_(parallelize),
              receiver_(std::forward<R>(receiver)),
              child_op_(
                  execution::connect(
                      std::forward<C>(child), _child_receiver{ this })) {}

        _bulk_op_state(const _bulk_op_state&)            = delete;
        _bulk_op_state& operator=(const _bulk_op_state&) = delete;
        _bulk_op_state(_bulk_op_state&&)                 = delete;
        _bulk_op_state& operator=(_bulk_op_state&&)      = delete;

        ~_bulk_op_state() noexcept { _destroy_values(); }

        void start() & noexcept { execution::start(child_op_); }

    private:
        void _destroy_values() noexcept {
            if (destroy_values_ != nullptr) {
                destroy_values_(value_storage_.data());
                destroy_values_ = nullptr;
            }
        }

        ATOM_ATTRS(ATOM_NODISCARD)
        auto _num_agents_required() const noexcept -> std::uint32_t {
            if (shape_ <= Shape{ 0 }) {
                return 0;
            }
            if (!parallelize_) {
                return 1;
            }
            using common_t         = std::common_type_t<Shape, std::uint32_t>;
            const auto parallelism = pool_->available_parallelism(type_);
            return static_cast<std::uint32_t>(
                std::min<common_t>(shape_, parallelism));
        }

        template <typename... Args>
        void _on_child_value(Args&&... args) noexcept {
            const std::uint32_t agents = _num_agents_required();
            if (agents == 0) {
                execution::set_value(
                    std::move(receiver_), std::forward<Args>(args)...);
                return;
            }

            if (agents == 1) {
                using tuple_t = std::tuple<std::decay_t<Args>...>;
                ATOM_TRY {
                    auto values = tuple_t(std::forward<Args>(args)...);
                    if constexpr (Chunked) {
                        std::apply(
                            [&](auto&... vals) {
                                fun_(Shape{ 0 }, shape_, vals...);
                            },
                            values);
                    } else {
                        std::apply(
                            [&](auto&... vals) {
                                for (Shape i = 0; i < shape_; ++i) {
                                    fun_(Shape(i), vals...);
                                }
                            },
                            values);
                    }
                    std::apply(
                        [&](auto&... vals) noexcept {
                            execution::set_value(
                                std::move(receiver_), std::move(vals)...);
                        },
                        values);
                }
                ATOM_CATCH(...) {
                    execution::set_error(
                        std::move(receiver_), std::current_exception());
                }
                return;
            }

            using tuple_t        = std::tuple<std::decay_t<Args>...>;
            _bulk_task* task_ptr = inline_tasks_.data();
            ATOM_TRY {
                std::construct_at(
                    reinterpret_cast<tuple_t*>(value_storage_.data()),
                    std::forward<Args>(args)...);
                destroy_values_ = +[](void* ptr) noexcept {
                    std::destroy_at(
                        std::launder(reinterpret_cast<tuple_t*>(ptr)));
                };
                run_chunk_ = +[](_bulk_op_state* self) noexcept {
                    self->template _run_agent<tuple_t>();
                };

                using common_t = std::common_type_t<Shape, std::uint32_t>;
                if (static_cast<common_t>(shape_) >
                    static_cast<common_t>(agents) * dynamic_min_per_agent) {
                    total_chunks_ =
                        static_cast<std::uint32_t>(std::min<common_t>(
                            shape_, static_cast<common_t>(agents) *
                                        dynamic_chunk_factor));
                } else {
                    total_chunks_ = agents;
                }

                next_chunk_.store(0, std::memory_order_relaxed);
                remaining_.store(agents, std::memory_order_relaxed);

                const std::uint32_t extra = agents - 1U;
                if (extra > inline_task_cap) [[unlikely]] {
                    // NOLINTNEXTLINE(modernize-avoid-c-arrays)
                    heap_tasks_ = std::make_unique<_bulk_task[]>(extra);
                    task_ptr    = heap_tasks_.get();
                }
                for (std::uint32_t i = 0; i < extra; ++i) {
                    task_ptr[i].state = this;
                }
            }
            ATOM_CATCH(...) {
                execution::set_error(
                    std::move(receiver_), std::current_exception());
                return;
            }

            // Enqueue (agents - 1) worker tasks onto the pool and execute one
            // worker loop inline on the current thread.
            const std::uint32_t extra = agents - 1U;
            for (std::uint32_t i = 0; i < extra; ++i) {
                if (!pool_->_enqueue(&task_ptr[i], type_)) [[unlikely]] {
                    run_chunk_(this);
                }
            }
            run_chunk_(this);
        }

        template <typename Tuple>
        void _run_agent() noexcept {
            auto& values =
                *std::launder(reinterpret_cast<Tuple*>(value_storage_.data()));

            for (;;) {
                const std::uint32_t chunk =
                    next_chunk_.fetch_add(1, std::memory_order_relaxed);
                if (chunk >= total_chunks_) {
                    break;
                }
                const auto [begin, end] =
                    _hybrid_pool::_even_share(shape_, chunk, total_chunks_);

                ATOM_TRY {
                    if constexpr (Chunked) {
                        std::apply(
                            [&](auto&... vals) {
                                fun_(begin, end, vals...);
                            },
                            values);
                    } else {
                        std::apply(
                            [&](auto&... vals) {
                                for (Shape i = begin; i < end; ++i) {
                                    fun_(Shape(i), vals...);
                                }
                            },
                            values);
                    }
                }
                ATOM_CATCH(...) {
                    if (!has_exception_.test_and_set(
                            std::memory_order_acq_rel)) {
                        exception_ = std::current_exception();
                    }
                    break;
                }
            }

            if (remaining_.fetch_sub(1, std::memory_order_acq_rel) == 1) {
                if (exception_) [[unlikely]] {
                    auto err = std::move(exception_);
                    execution::set_error(
                        static_cast<Receiver&&>(receiver_),
                        // NOLINTNEXTLINE(performance-move-const-arg)
                        std::move(err));
                } else {
                    std::apply(
                        [&](auto&... vals) noexcept {
                            execution::set_value(
                                static_cast<Receiver&&>(receiver_),
                                std::move(vals)...);
                        },
                        values);
                }
            }
        }

        hybrid_thread_pool* pool_;
        core_type type_;
        Shape shape_;
        ATOM_NO_UNIQUE_ADDR Fun fun_;
        bool parallelize_;
        ATOM_NO_UNIQUE_ADDR Receiver receiver_;
        _child_op_t child_op_;

        alignas(_storage_traits::align)
            std::array<std::byte, _storage_traits::size> value_storage_{};
        void (*destroy_values_)(void*) noexcept      = nullptr;
        void (*run_chunk_)(_bulk_op_state*) noexcept = nullptr;

        std::uint32_t total_chunks_{ 0 };
        std::atomic<std::uint32_t> next_chunk_{ 0 };
        std::atomic<std::uint32_t> remaining_{ 0 };
        std::atomic_flag has_exception_;
        std::exception_ptr exception_;
        std::array<_bulk_task, inline_task_cap> inline_tasks_;
        // NOLINTNEXTLINE(modernize-avoid-c-arrays)
        std::unique_ptr<_bulk_task[]> heap_tasks_;
    };

    template <typename Child, typename Shape, typename Fun, bool Chunked>
    class _bulk_sender {
        template <typename ChildCv, typename... Env>
        using _sigs_t = _hybrid_pool::_bulk_completion_sigs<
            execution::completion_signatures_of_t<ChildCv, Env...>>::type;

    public:
        using sender_concept = execution::sender_tag;

        template <typename C, typename F>
        constexpr _bulk_sender(
            hybrid_thread_pool* pool, core_type kind, Shape shape, F&& fun,
            bool parallelize, C&& child)
            : pool_(pool), type_(kind), shape_(shape),
              fun_(std::forward<F>(fun)), parallelize_(parallelize),
              child_(std::forward<C>(child)) {}

        template <typename Env>
        ATOM_ATTRS(ATOM_NODISCARD)
        auto get_completion_signatures(Env&&) const& noexcept
            -> _sigs_t<const Child&, std::remove_cvref_t<Env>> {
            return {};
        }

        template <typename Env>
        ATOM_ATTRS(ATOM_NODISCARD)
        auto get_completion_signatures(Env&&) && noexcept
            -> _sigs_t<Child, std::remove_cvref_t<Env>> {
            return {};
        }

        template <typename Self, typename... Env>
        static consteval auto get_completion_signatures() noexcept -> _sigs_t<
            decltype(forward_like<Self>(std::declval<Child&>())),
            std::remove_cvref_t<Env>...> {
            return {};
        }

        ATOM_ATTRS(ATOM_NODISCARD) constexpr auto get_env() const noexcept {
            auto child_env = execution::get_env(child_);
            return _bulk_env<decltype(child_env)>{ pool_, type_,
                                                   std::move(child_env) };
        }

        template <execution::receiver Receiver>
        ATOM_ATTRS(ATOM_NODISCARD)
        auto connect(Receiver&& receiver) && {
            return _bulk_op_state<
                Child, Shape, Fun, Chunked, std::decay_t<Receiver>>(
                pool_, type_, shape_, std::move(fun_), parallelize_,
                std::move(child_), std::forward<Receiver>(receiver));
        }

        template <execution::receiver Receiver>
        requires std::copy_constructible<Child> && std::copy_constructible<Fun>
        ATOM_ATTRS(ATOM_NODISCARD)
        auto connect(Receiver&& receiver) const& {
            return _bulk_op_state<
                const Child&, Shape, Fun, Chunked, std::decay_t<Receiver>>(
                pool_, type_, shape_, fun_, parallelize_, child_,
                std::forward<Receiver>(receiver));
        }

    private:
        hybrid_thread_pool* pool_;
        core_type type_;
        Shape shape_;
        ATOM_NO_UNIQUE_ADDR Fun fun_;
        bool parallelize_;
        Child child_;
    };

    class _domain : public execution::default_domain {
        template <typename Child, typename Env>
        static constexpr bool _has_pool_completion_scheduler() noexcept {
            return (requires(const Child& child, const Env& env) {
                       {
                           execution::get_completion_scheduler<
                               execution::set_value_t>(
                               execution::get_env(child), env)
                       } -> std::same_as<_scheduler>;
                   }) || (requires(const Child& child) {
                       {
                           execution::get_completion_scheduler<
                               execution::set_value_t>(
                               execution::get_env(child))
                       } -> std::same_as<_scheduler>;
                   });
        }

        template <typename Child, typename Env>
        static constexpr auto
            _get_pool_scheduler(const Child& child, const Env& env) noexcept
            -> _scheduler {
            if constexpr (requires {
                              {
                                  execution::get_completion_scheduler<
                                      execution::set_value_t>(
                                      execution::get_env(child), env)
                              } -> std::same_as<_scheduler>;
                          }) {
                return execution::get_completion_scheduler<
                    execution::set_value_t>(execution::get_env(child), env);
            } else {
                return execution::get_completion_scheduler<
                    execution::set_value_t>(execution::get_env(child));
            }
        }

        template <typename Sender, typename Env>
        static constexpr auto _transform_bulk(Sender&& sndr, const Env& env) {
            auto&& [tag, data, child] = sndr;
            auto&& [pol, shape, fun]  = data;
            using tag_t               = std::remove_cvref_t<decltype(tag)>;
            using child_t             = std::remove_cvref_t<decltype(child)>;
            using shape_t             = std::remove_cvref_t<decltype(shape)>;
            using fun_t               = std::remove_cvref_t<decltype(fun)>;

            if constexpr (_has_pool_completion_scheduler<child_t, Env>()) {
                const _scheduler sch = _get_pool_scheduler(child, env);
                using policy_t = decltype(_hybrid_pool::_unwrap_policy(pol));
                constexpr bool parallelize =
                    _hybrid_pool::_is_parallel_policy<policy_t>();
                constexpr bool chunked =
                    _hybrid_pool::_is_bulk_chunked_tag<tag_t>();

                return _bulk_sender<child_t, shape_t, fun_t, chunked>{
                    sch.pool_,   sch.type_,
                    shape,       forward_like<Sender>(fun),
                    parallelize, forward_like<Sender>(child)
                };
            } else {
                return std::forward<Sender>(sndr);
            }
        }

    public:
        using execution::default_domain::transform_sender;

        // C++26 / stdexec signature: transform_sender(set_value_t, sndr, env)
        template <_hybrid_pool::_bulk_sender_expr Sender, typename Env>
        static constexpr auto transform_sender(
            execution::set_value_t, Sender&& sndr, const Env& env) {
            return _transform_bulk(std::forward<Sender>(sndr), env);
        }

        // P2300 / beman signature: transform_sender(sndr, env)
        template <_hybrid_pool::_bulk_sender_expr Sender, typename Env>
        static constexpr auto transform_sender(Sender&& sndr, const Env& env) {
            return _transform_bulk(std::forward<Sender>(sndr), env);
        }
    };

    class _scheduler {
    public:
        using scheduler_concept = execution::scheduler_tag;

        ATOM_ATTRS(ATOM_NODISCARD)
        constexpr auto schedule() const noexcept -> _sender {
            return _sender{ pool_, type_ };
        }

        ATOM_ATTRS(ATOM_NODISCARD)
        constexpr core_type get_core_type() const noexcept { return type_; }

        constexpr void set_request_core_type(core_type tp) noexcept {
            type_ = tp;
        }

        constexpr bool operator==(const _scheduler&) const noexcept = default;

        ATOM_ATTRS(ATOM_NODISCARD)
        static constexpr auto
            query(execution::get_forward_progress_guarantee_t) noexcept
            -> execution::forward_progress_guarantee {
            return execution::forward_progress_guarantee::parallel;
        }

        template <typename Tag, typename... Env>
        ATOM_ATTRS(ATOM_NODISCARD)
        constexpr auto query(
            execution::get_completion_scheduler_t<Tag>,
            const Env&...) const noexcept -> _scheduler {
            return *this;
        }

        template <typename Tag, typename... Env>
        ATOM_ATTRS(ATOM_NODISCARD)
        static constexpr auto query(
            execution::get_completion_domain_t<Tag>, const Env&...) noexcept
            -> _domain {
            return {};
        }

        template <typename... Env>
        ATOM_ATTRS(ATOM_NODISCARD)
        static constexpr auto query(
            execution::get_domain_t, const Env&...) noexcept -> _domain {
            return {};
        }

    private:
        friend class hybrid_thread_pool;
        friend class hybrid_thread_pool::_env;
        friend class hybrid_thread_pool::_domain;
        friend class hybrid_thread_pool::_sender;

        template <typename ChildEnv>
        friend class hybrid_thread_pool::_bulk_env;

        constexpr _scheduler(hybrid_thread_pool* pool, core_type kind) noexcept
            : pool_(pool), type_(kind) {}

        hybrid_thread_pool* pool_;
        core_type type_;
    };

    hybrid_thread_pool()
        : num_p_cores_(_get_num_p_cores()),
          num_e_cores_(
              static_cast<std::uint32_t>(_get_cores().size()) - num_p_cores_),
          workers_(
              // NOLINTNEXTLINE(modernize-avoid-c-arrays)
              std::make_unique<_worker_context[]>(num_p_cores_ + num_e_cores_)),
          running_(false) {
        ATOM_ASSERT(num_p_cores_ > 0);
        run();
    }

    hybrid_thread_pool(const hybrid_thread_pool&)            = delete;
    hybrid_thread_pool& operator=(const hybrid_thread_pool&) = delete;
    hybrid_thread_pool(hybrid_thread_pool&&)                 = delete;
    hybrid_thread_pool& operator=(hybrid_thread_pool&&)      = delete;

    ~hybrid_thread_pool() { stop(); }

    /// @brief Returns a scheduler targeting @p kind.
    ATOM_ATTRS(ATOM_NODISCARD)
    _scheduler get_scheduler(core_type kind = core_type::any) noexcept {
        return _scheduler{ this, kind };
    }

    /// @brief Returns a scheduler that targets P cores.
    ATOM_ATTRS(ATOM_NODISCARD)
    _scheduler get_performance_scheduler() noexcept {
        return get_scheduler(core_type::performance);
    }

    /// @brief Returns a scheduler that targets E cores.
    ATOM_ATTRS(ATOM_NODISCARD)
    _scheduler get_efficiency_scheduler() noexcept {
        return get_scheduler(core_type::efficiency);
    }

    /// @brief Returns the number of P-core worker threads.
    ATOM_ATTRS(ATOM_NODISCARD) std::uint32_t num_p_cores() const noexcept {
        return num_p_cores_;
    }

    /// @brief Returns the number of E-core worker threads.
    ATOM_ATTRS(ATOM_NODISCARD) std::uint32_t num_e_cores() const noexcept {
        return num_e_cores_;
    }

    /// @brief Returns the number of worker threads available for @p kind.
    ATOM_ATTRS(ATOM_NODISCARD)
    std::uint32_t
        available_parallelism(core_type kind = core_type::any) const noexcept {
        ATOM_ASSUME(num_p_cores_ > 0);
        switch (kind) {
        case core_type::performance:
            return num_p_cores_;
        case core_type::efficiency:
            return num_e_cores_ != 0 ? num_e_cores_ : num_p_cores_;
        case core_type::any:
        default:
            return num_p_cores_ + num_e_cores_;
        }
    }

    /**
     * @brief Starts all worker threads and binds each to its physical core.
     *
     * Does nothing if the pool is already running. Throws if thread creation
     * or core affinity binding fails, cleaning up any started workers.
     */
    void run() {
        bool expected = false;
        if (!running_.compare_exchange_strong(
                expected, true, std::memory_order_acq_rel)) {
            return;
        }

        const auto& cores         = _get_cores();
        const std::uint32_t total = num_p_cores_ + num_e_cores_;

        first_idle_p_core_.head.store(ncore, std::memory_order_relaxed);
        first_idle_e_core_.head.store(ncore, std::memory_order_relaxed);
        for (std::uint32_t i = 0; i < total; ++i) {
            workers_[i].next_idle.store(ncore, std::memory_order_relaxed);
            workers_[i].in_idle_stack.store(false, std::memory_order_relaxed);
            workers_[i].busy.store(false, std::memory_order_relaxed);
        }

        struct _startup_sync {
            std::atomic<std::uint32_t> ready_count{ 0 };
            std::atomic<bool> failed{ false };
            std::atomic_flag error_claimed;
            std::exception_ptr error;
        };

        _startup_sync sync;
        std::uint32_t launched = 0;

        auto wait_for_launched = [&]() noexcept {
            std::uint32_t count =
                sync.ready_count.load(std::memory_order_acquire);
            while (count < launched) {
                sync.ready_count.wait(count, std::memory_order_acquire);
                count = sync.ready_count.load(std::memory_order_acquire);
            }
        };

        auto guard = make_exception_guard([&]() noexcept {
            wait_for_launched();
            stop();
        });

        threads_.reserve(total);
        for (std::uint32_t i = 0; i < total; ++i) {
            const std::uint32_t logical = cores[i];
            if (i < num_p_cores_) {
                threads_.emplace_back([this, logical, i, &sync] {
                    _worker_entry<core_type::performance>(logical, i, sync);
                });
            } else {
                threads_.emplace_back([this, logical, i, &sync] {
                    _worker_entry<core_type::efficiency>(logical, i, sync);
                });
            }
            ++launched;
        }

        wait_for_launched();

        if (sync.failed.load(std::memory_order_acquire)) [[unlikely]] {
            std::rethrow_exception(sync.error);
        }

        guard.dismiss();
    }

    /**
     * @brief Stops the pool, drains accepted work, and joins all workers.
     */
    void stop() noexcept {
        running_.store(false, std::memory_order_release);
        for (auto& thread : threads_) {
            if (thread.joinable()) {
                thread.join();
            }
        }
        threads_.clear();
    }

private:
    template <core_type CoreType>
    auto _idle_stack_for() noexcept -> _idle_stack& {
        if constexpr (CoreType == core_type::performance) {
            return first_idle_p_core_;
        } else {
            return first_idle_e_core_;
        }
    }

    void _push_idle(_idle_stack& stack, std::uint32_t idx) noexcept {
        if (workers_[idx].in_idle_stack.load(std::memory_order_acquire)) {
            return;
        }
        workers_[idx].in_idle_stack.store(true, std::memory_order_relaxed);
        std::uint64_t old = stack.head.load(std::memory_order_relaxed);
        for (;;) {
            const auto old_idx  = static_cast<std::uint32_t>(old);
            const auto next_tag = (old >> tag_shift) + 1U;
            workers_[idx].next_idle.store(old_idx, std::memory_order_relaxed);
            const std::uint64_t desired = (next_tag << tag_shift) | idx;
            if (stack.head.compare_exchange_weak(
                    old, desired, std::memory_order_release,
                    std::memory_order_relaxed)) {
                return;
            }
        }
    }

    auto _pop_idle_raw(_idle_stack& stack) noexcept -> std::uint32_t {
        std::uint64_t old = stack.head.load(std::memory_order_acquire);
        for (;;) {
            const auto idx = static_cast<std::uint32_t>(old);
            if (idx == ncore) {
                return ncore;
            }
            const auto next_idx =
                workers_[idx].next_idle.load(std::memory_order_relaxed);
            const auto next_tag         = (old >> tag_shift) + 1U;
            const std::uint64_t desired = (next_tag << tag_shift) | next_idx;
            if (stack.head.compare_exchange_weak(
                    old, desired, std::memory_order_acq_rel,
                    std::memory_order_acquire)) {
                workers_[idx].in_idle_stack.store(
                    false, std::memory_order_release);
                return idx;
            }
        }
    }

    auto _pop_idle(_idle_stack& stack) noexcept -> std::uint32_t {
        for (;;) {
            const std::uint32_t idx = _pop_idle_raw(stack);
            if (idx == ncore) {
                return ncore;
            }
            if (!workers_[idx].busy.exchange(true, std::memory_order_acq_rel)) {
                return idx;
            }
        }
    }

    void _enqueue_typed(
        _task_base* task, _idle_stack& idle_stack,
        intrusive_lifo_queue<&_task_base::next>& global_q) noexcept {
        if (const std::uint32_t idx = _pop_idle(idle_stack); idx != ncore) {
            workers_[idx].queue.push_back(task);
            return;
        }
        global_q.push_back(task);
    }

    auto _enqueue(_task_base* task, core_type tp) noexcept -> bool {
        if (!running_.load(std::memory_order_acquire)) [[unlikely]] {
            return false;
        }

        if (num_e_cores_ == 0) {
            _enqueue_typed(task, first_idle_p_core_, p_tasks_);
            return true;
        }

        switch (tp) {
        case core_type::performance:
            _enqueue_typed(task, first_idle_p_core_, p_tasks_);
            return true;

        case core_type::efficiency:
            _enqueue_typed(task, first_idle_e_core_, e_tasks_);
            return true;

        case core_type::any:
        default:
            if (const std::uint32_t idx = _pop_idle(first_idle_p_core_);
                idx != ncore) {
                workers_[idx].queue.push_back(task);
                return true;
            }
            if (const std::uint32_t idx = _pop_idle(first_idle_e_core_);
                idx != ncore) {
                workers_[idx].queue.push_back(task);
                return true;
            }
            tasks_.push_back(task);
            return true;
        }
    }

    template <core_type CoreType>
    auto _try_pop_task(std::uint32_t i) noexcept -> _task_base* {
        if (_task_base* task = workers_[i].queue.pop_front(); task != nullptr) {
            return task;
        }
        if constexpr (CoreType == core_type::performance) {
            if (_task_base* task = p_tasks_.pop_back(); task != nullptr) {
                return task;
            }
        } else {
            if (_task_base* task = e_tasks_.pop_back(); task != nullptr) {
                return task;
            }
        }
        if (num_e_cores_ != 0) {
            return tasks_.pop_back();
        }
        return nullptr;
    }

    template <core_type CoreType, typename Sync>
    void _worker_entry(
        std::uint32_t logical, std::uint32_t i, Sync& sync) noexcept {
        ATOM_TRY { set_affinity(logical); }
        ATOM_CATCH(...) {
            if (!sync.error_claimed.test_and_set(std::memory_order_acq_rel)) {
                sync.error = std::current_exception();
            }
            sync.failed.store(true, std::memory_order_release);
            sync.ready_count.fetch_add(1, std::memory_order_release);
            sync.ready_count.notify_one();
            return;
        }

        _push_idle(_idle_stack_for<CoreType>(), i);
        sync.ready_count.fetch_add(1, std::memory_order_release);
        sync.ready_count.notify_one();

        _work_on_core<CoreType>(i);
    }

    template <core_type CoreType>
    void _work_on_core(std::uint32_t i) noexcept {
        auto& idle_stack         = _idle_stack_for<CoreType>();
        std::uint32_t idle_spins = 0;
        bool ran_task            = false;

        while (running_.load(std::memory_order_acquire)) {
            if (_task_base* task = _try_pop_task<CoreType>(i);
                task != nullptr) {
                idle_spins = 0;
                ran_task   = true;
                workers_[i].busy.store(true, std::memory_order_release);
                task->execute(task);
                continue;
            }

            if (ran_task) {
                ran_task = false;
                workers_[i].busy.store(false, std::memory_order_release);
            }
            if (!workers_[i].busy.load(std::memory_order_acquire)) {
                _push_idle(idle_stack, i);
            }
            if (idle_spins < max_spin_time) {
                ++idle_spins;
                cpu_relax();
            } else {
                std::this_thread::yield();
            }
        }

        while (_task_base* task = _try_pop_task<CoreType>(i)) {
            task->execute(task);
        }
    }

    std::uint32_t num_p_cores_;
    std::uint32_t num_e_cores_;

    _idle_stack first_idle_p_core_;
    _idle_stack first_idle_e_core_;
    intrusive_lifo_queue<&_task_base::next> tasks_;
    intrusive_lifo_queue<&_task_base::next> p_tasks_;
    intrusive_lifo_queue<&_task_base::next> e_tasks_;

    // NOLINTNEXTLINE(modernize-avoid-c-arrays)
    std::unique_ptr<_worker_context[]> workers_;
    std::vector<std::thread> threads_;

    alignas(hdi_size) std::atomic<bool> running_;
};

template <typename Tag, typename... Env>
ATOM_ATTRS(ATOM_NODISCARD)
constexpr auto hybrid_thread_pool::_env::query(
    execution::get_completion_scheduler_t<Tag>, const Env&...) const noexcept
    -> _scheduler {
    return _scheduler{ pool_, type_ };
}

template <typename Tag, typename... Env>
ATOM_ATTRS(ATOM_NODISCARD)
constexpr auto hybrid_thread_pool::_env::query(
    execution::get_completion_domain_t<Tag>, const Env&...) const noexcept
    -> _domain {
    return {};
}

template <typename... Env>
ATOM_ATTRS(ATOM_NODISCARD)
constexpr auto hybrid_thread_pool::_env::query(
    execution::get_domain_t, const Env&...) const noexcept -> _domain {
    return {};
}

template <typename ChildEnv>
template <typename... Env>
ATOM_ATTRS(ATOM_NODISCARD)
constexpr auto hybrid_thread_pool::_bulk_env<ChildEnv>::query(
    execution::get_completion_scheduler_t<execution::set_value_t>,
    const Env&...) const noexcept -> _scheduler {
    return _scheduler{ pool_, type_ };
}

template <typename ChildEnv>
template <typename... Env>
ATOM_ATTRS(ATOM_NODISCARD)
constexpr auto hybrid_thread_pool::_bulk_env<ChildEnv>::query(
    execution::get_completion_domain_t<execution::set_value_t>,
    const Env&...) const noexcept -> _domain {
    return {};
}

template <typename ChildEnv>
template <typename... Env>
ATOM_ATTRS(ATOM_NODISCARD)
constexpr auto hybrid_thread_pool::_bulk_env<ChildEnv>::query(
    execution::get_domain_t, const Env&...) const noexcept -> _domain {
    return {};
}

} // namespace neutecs
