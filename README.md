# Neutron

Language: English | [简体中文](docs/zh/readme.md)

Neutron is a header-only C++20 utility library for data-oriented and engine-style
code. The project currently centers on an archetype-based ECS and also provides
reflection helpers, sender/receiver-style execution utilities, compact
containers, and memory-oriented building blocks that are useful in low-level
runtime code.

## Highlights

- Header-only and easy to embed in an existing CMake project.
- Archetype-based ECS with entity recycling, batch spawn/kill, and deferred
  structural edits.
- Declarative world descriptors with staged systems and compile-time metadata.
- Compile-time validation for ordering constraints and a range of ECS access
  conflicts.
- Execution utilities that can forward to standard facilities or `stdexec`
  when available, while keeping an in-tree fallback.
- Reflection helpers for aggregates and opt-in support for non-aggregate
  types, with a more advanced direction planned for C++26-era reflection.
- Utility containers such as `smvec`, `shift_map`, `sparse_map`,
  `flat_hash_map`, and `object_pool`.

## Requirements

- A C++20 compiler
- CMake 3.21 or newer
- If you build with Clang through the provided CMake target, Neutron enables
  `-fexperimental-library` automatically so `std::execution::par` and newer
  execution-related facilities remain usable, especially on libc++ setups
  where some versions still require that flag.

## Integrating Neutron

The simplest integration path is to add the directory and link the interface
target:

```cmake
add_subdirectory(${NEUTRON_ROOT_DIR})

# target_link_libraries(my_target PRIVATE atom::neutron)
target_link_libraries(my_target PRIVATE neutron)
```

Neutron exposes the `neutron` interface target and the `atom::neutron` alias.
Because the library is header-only, linking mainly propagates include
directories and required compile options.

### C++20 Modules

Configure with `-DNEUTRON_BUILD_MODULE=ON` and link `neutron_module` (alias
`atom::neutron_module`). Everything is then a module, from C++20 on: the
standard library (`std`, built from the sources the standard library ships),
the execution backend (`stdexec` or `beman.execution`) and `neutron`. It needs
GCC 15+ or Clang 18.1.2+ with libc++/libstdc++, and a CMake generator that
supports C++20 modules (see
[cmake-cxxmodules(7)](https://cmake.org/cmake/help/latest/manual/cmake-cxxmodules.7.html)).

Linking `neutron_module` defines `ATOM_USES_MODULES`, which turns every public
header of neutron into its macros plus `import std; import neutron;`, so the
same source works in both modes:

```cpp
#include <neutron/small_vector.hpp> // first: also imports std and neutron

int main() {
    neutron::small_vector<int, 4> numbers{ 1, 2, 3 };
}
```

- Only the public API is exported: names under `_name`, `internal::` and other
  implementation namespaces stay internal to the module.
- Modules cannot export macros. The headers still provide them, e.g. `ATOM_*`
  and `REFL_MEMBERS`; `<neutron/macros.hpp>` provides only the macros.
- Include the headers of neutron before `import std;`: GCC rejects the
  macro-only standard headers they include after it.
- The `std::execution` backend is not supported by the module yet.

#### Writing headers

- A declaration of the public API is marked with `ATOM_EXPORT`; a namespace
  holding a using-directive that importers need is exported as a whole.
- Includes of standard, system and third-party headers are wrapped in
  `#ifndef ATOM_BUILDING_MODULE`: the module gets them from `import std;` or
  from the global module fragment of `modules/neutron.cppm`.
- New platform or third-party headers are added to that global module fragment.
- With the module, the tests write `import std; import neutron;` themselves
  and include no header of neutron but the macro-only
  `neutron/detail/utility/macros.hpp`, before the imports. A test of
  internals, which the module does not export, is listed in `internal_tests`
  of `CMakeLists.txt`. It is compiled as an implementation unit of `neutron`,
  which imports std.

## ECS Quick Start

The ECS API lives in [`<neutron/ecs.hpp>`](include/neutron/ecs.hpp). Components
are plain C++ types tagged with `component_concept`, systems are regular
functions, and world descriptors define how those systems are scheduled.

```cpp
#include <cstddef>
#include <memory>
#include <neutron/ecs.hpp>

struct Position {
    using component_concept = neutron::component_tag;
    float x{};
    float y{};
};

struct Velocity {
    using component_concept = neutron::component_tag;
    float x{};
    float y{};
};

template <typename... Filters>
using query = neutron::basic_querior<std::allocator<std::byte>, 8, Filters...>;

void integrate(query<neutron::with<Position&, Velocity&>> movers) {
    for (auto&& [position, velocity] : movers.get()) {
        position.x += velocity.x;
        position.y += velocity.y;
    }
}

constexpr auto game_world =
    neutron::world_desc |
    neutron::add_systems<neutron::stage::update, &integrate>;

int main() {
    neutron::run_envs_for<std::allocator<std::byte>, game_world> envs;
    auto& world = std::get<0>(envs).get<0>();

    world.spawn(Position{0.0f, 0.0f}, Velocity{1.0f, 0.5f});
    world.spawn(Position{10.0f, -3.0f});

    neutron::this_thread::sync_wait(
        envs.run<neutron::stage::update>(
            neutron::execution::inline_scheduler{}, {}));
}
```

What this example demonstrates:

- `component_concept` marks a type as an ECS component.
- `basic_querior` can be constructed from a world and filtered with
  `with`, `without`, and `withany`.
- `envs.run<stage::update>(scheduler, time)` runs the update stage through
  a sender that `this_thread::sync_wait` waits on.

## Direct World Operations

In most cases this is not the recommended layer unless you know exactly why you
want direct storage access.

If you only want the storage layer, `world_base` and
`basic_world<world_descriptor_t<>>` also support direct structural editing:

```cpp
neutron::world_base<> world;

auto entity = world.spawn(Position{1.0f, 2.0f});
world.add_components(entity, Velocity{3.0f, 4.0f});
world.remove_components<Velocity>(entity);

auto batch = world.spawn_n(1024, Position{}, Velocity{});
world.kill(batch);
```

For deferred structural edits, use `neutron::command_buffer<>`:

```cpp
neutron::world_base<> world;
neutron::command_block_pool<std::allocator<std::byte>> pool;
neutron::command_buffer<> commands{&pool};

auto future = commands.spawn(Position{1.0f, 2.0f});
commands.add_components(future, Velocity{3.0f, 4.0f});
commands.apply(world);
```

A `basic_world` only holds storage and cannot run on its own. To run systems,
use `run_envs_for<allocator, descriptor...>`: it keeps the runtime state of each
world (clocks, tick rates) next to it, see `env.params<I>()`.

The direct API also includes `reserve`, `spawn_n`, `is_alive`, `kill`, and
component add/remove operations for batch-oriented workflows.

## Descriptors, Scheduling, and System Inputs

World descriptors are built by composing small adapters:

- `add_systems<stage, ...>` registers systems for a stage.
- `execute<group<N>>` assigns a grouped execution order.
- `execute<individual>` lets a world run on its own execution path.
- `execute<interval<...>>` and `execute<dynamic_interval<>>` control update
  cadence.
- `enable_render` and `enable_events` attach render and event metadata.

Systems can request more than just component queries. Neutron also supports:

- `basic_commands<>` for structural edits through command buffers
- `res<T...>` for resources owned by the world
- `global<T...>` for externally bound shared state
- `local<T...>` for per-system local storage

For multi-world execution, the runtime helpers in
[`<neutron/ecs.hpp>`](include/neutron/ecs.hpp) and
[`<neutron/execution_resources.hpp>`](include/neutron/execution_resources.hpp)
cover patterns such as `run_envs_for` and `make_runtime`.

The descriptor system derives metadata at compile time, which helps reduce
runtime overhead.

For a more complete end-to-end example, take a look at
[`app.hpp`](test/include/app.hpp) and the `electron` repository's
[`example/src/main.cpp`](https://github.com/Shucharjer/electron/blob/main/example/src/main.cpp). The example wires Neutron
into a real application flow with rendering and an ImGui-backed "hello world"
window.

## Other Public Modules

### Execution

[`<neutron/execution.hpp>`](include/neutron/execution.hpp) exposes a
sender/receiver-style execution layer. If a standard implementation or
`stdexec` is available, Neutron forwards to it; otherwise the in-tree fallback
is used.

```cpp
#include <neutron/execution.hpp>

auto sndr = neutron::execution::just(40)
          | neutron::execution::then([](int value) { return value + 2; });

auto [answer] = neutron::this_thread::sync_wait(std::move(sndr)).value();
```

### Reflection

[`<neutron/reflection.hpp>`](include/neutron/reflection.hpp) provides
compile-time member inspection for aggregates:

```cpp
#include <neutron/reflection.hpp>

struct Vec2 {
    float x;
    float y;
};

static_assert(neutron::member_count_of<Vec2>() == 2);
constexpr auto names = neutron::member_names_of<Vec2>();
```

For non-aggregate types, opt in with `REFL_MEMBERS(Type, ...)`.

### Containers and Utilities

Useful entry points include:

- [`<neutron/smvec.hpp>`](include/neutron/smvec.hpp): a vector-like container
  with inline storage.
- [`<neutron/sparse_map.hpp>`](include/neutron/sparse_map.hpp): a very fast
  associative container that trades memory for speed.
- [`<neutron/shift_map.hpp>`](include/neutron/shift_map.hpp): a `sparse_map`
  variant optimized for index-oriented storage and generation-aware
  identifiers.
- [`<neutron/flat_hash_map.hpp>`](include/neutron/flat_hash_map.hpp): a
  general-purpose high-performance associative container.
- [`<neutron/object_pool.hpp>`](include/neutron/object_pool.hpp): pooled
  object storage utilities.
- [`<neutron/polymorphic.hpp>`](include/neutron/polymorphic.hpp) for
  lightweight type-erased polymorphism.
- [`<neutron/ranges.hpp>`](include/neutron/ranges.hpp): range helpers such as
  `ranges::to`, adaptor-closure support, and related concepts.
- [`<neutron/memory.hpp>`](include/neutron/memory.hpp): storage-aware memory
  helpers including `uninitialized_*` building blocks.
- [`<neutron/functional.hpp>`](include/neutron/functional.hpp): low-overhead
  callable and dispatch utilities.

## Command-line options

Include `<neutron/args.hpp>` or import `neutron`. Define each option with its
prefix, name and value type. Integers use decimal notation. Boolean options
are flags. String views and the arguments after `--` borrow storage from `argv`.

```cpp
using count = neutron::option<"-", "n", int>;
using file = neutron::option<"--", "file", std::string_view>;
using verbose = neutron::option<"--", "verbose", bool>;
neutron::options<count, file, verbose> args;
if (!args.parse(argc, argv)) {
    args.print_usage(argv[0]);
    return 1;
}
auto path = args.get<file>().value;
```

Both `--file input` and `--file=input` work. Use `=` when the value itself
matches an option. Repeated options keep their last value and track their
occurrences in `count`. A successful parse replaces the previous result.
Invalid input leaves it unchanged. The parser reports the first invalid
option with its `argv` index and the reason on `std::cerr`. Pass an output
stream as the third argument to `parse` to capture diagnostics.
Use `args.remaining` to read the arguments
after `--`.

## Examples

Short, self-contained programs live in [`examples/`](examples). Build them
with `-DBUILD_NEUTRON_EXAMPLES=ON`; each file becomes an `examples.<name>`
target and is also registered with CTest.

## Building Tests and Benchmarks

Neutron can be configured as a standalone CMake project:

```bash
cmake -S third_party/neutron -B build/neutron -DBUILD_NEUTRON_TESTING=ON -DNEUTRON_USES_STDEXEC=ON
cmake --build build/neutron
ctest --test-dir build/neutron
```

The `neutron_tests` target links the unit tests into one executable. Run
`neutron_tests --filter ecs.core` to select cases by a substring of their
dotted path. The compile-failure checks and examples remain separate CTest
entries.

Only `main.cpp` lives directly under `tests/src`. Each source in a subdirectory
defines an entry point named after its relative path. For example,
`args/options.cpp` defines `extern "C++" int test_args_options()` and returns
`neutron_test::result()`. CMake collects these entries automatically.

To enable benchmarks, add `-DBUILD_NEUTRON_BENCHMARK=ON`. The benchmark build
uses Google Benchmark through CMake `FetchContent`.

## License

Neutron is released under the MIT + NO CLAUDE License (MITNC-1.0). See [LICENSE](LICENSE) for details.
