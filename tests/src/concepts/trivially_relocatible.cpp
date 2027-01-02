#include <neutecs/macros.hpp>
#ifdef ATOM_USES_MODULES
import std;
import neutecs;
#else
    #include <cstddef>
    #include <memory>
    #include <string>
    #include <vector>
    #include <neutecs/concepts.hpp>
#endif
#include "require.hpp"

using namespace neutecs;

namespace {

/// Scoped enumeration.
enum class color : unsigned char {
    red
};

/// Trivially copyable aggregate.
struct plain {
    int a;
    double b;
};

/// Aggregate of arrays, enums and pointers.
struct nested {
    plain inner[2];
    color tint;
    int* ptr;
};

/// Private data members do not affect relocatability.
struct private_members {
public:
    int get() const noexcept { return value_; }

private:
    int value_ = 0;
};

/// Explicitly defaulted special members stay trivial.
struct defaulted_ops {
    defaulted_ops()                                = default;
    defaulted_ops(const defaulted_ops&)            = default;
    defaulted_ops(defaulted_ops&&)                 = default;
    defaulted_ops& operator=(const defaulted_ops&) = default;
    defaulted_ops& operator=(defaulted_ops&&)      = default;
    ~defaulted_ops()                               = default;
    int value;
};

/// Non-virtual derivation from a trivial base.
struct derived_plain : plain {
    int extra;
};

/// Union of scalars.
union scalar_union {
    int i;
    float f;
};

/// User-provided move operations.
struct user_move {
    user_move() = default;
    user_move(user_move&&) noexcept {}
    user_move& operator=(user_move&&) noexcept { return *this; }
};

/// User-provided copy operations.
struct user_copy {
    user_copy() = default;
    user_copy(const user_copy&) {}
    user_copy& operator=(const user_copy&) { return *this; }
};

#if ATOM_HAS_REFLECTION
struct default_moves {
    default_moves(const default_moves&) {}
    default_moves(default_moves&&) = default;
    default_moves& operator=(const default_moves&) { return *this; }
    default_moves& operator=(default_moves&&) = default;
};

struct copy_assignment_only {
    copy_assignment_only(copy_assignment_only&&) = default;
    copy_assignment_only& operator=(const copy_assignment_only&) {
        return *this;
    }
};

static_assert(trivially_relocatible<default_moves>);
static_assert(!trivially_relocatible<copy_assignment_only>);
#endif

/// User-provided destructor.
struct user_dtor {
    ~user_dtor() {}
};

/// Member of a non-trivial standard library type.
struct holds_string {
    std::string value;
};

/// Member with user-provided moves.
struct holds_user_move {
    user_move value;
};

/// Base with user-provided moves.
struct derived_user_move : user_move {};

/// Virtual bases make copies non-trivial.
struct virtual_base : virtual plain {};

/// Only pointers to it are used.
struct incomplete;

// satisfied by: scalars
static_assert(trivially_relocatible<int>);
static_assert(trivially_relocatible<const int>);
static_assert(trivially_relocatible<volatile int>);
static_assert(trivially_relocatible<double>);
static_assert(trivially_relocatible<color>);
static_assert(trivially_relocatible<std::nullptr_t>);
static_assert(trivially_relocatible<int*>);
static_assert(trivially_relocatible<incomplete*>);
static_assert(trivially_relocatible<void (*)()>);
static_assert(trivially_relocatible<int plain::*>);

// satisfied by: trivially copyable classes
static_assert(trivially_relocatible<plain>);
static_assert(trivially_relocatible<const plain>);
static_assert(trivially_relocatible<nested>);
static_assert(trivially_relocatible<private_members>);
static_assert(trivially_relocatible<defaulted_ops>);
static_assert(trivially_relocatible<derived_plain>);
static_assert(trivially_relocatible<scalar_union>);

// satisfied by: arrays of relocatable elements
static_assert(trivially_relocatible<int[3]>);
static_assert(trivially_relocatible<plain[2][2]>);
static_assert(trivially_relocatible<const nested[4]>);

// rejected: non-object types
static_assert(!trivially_relocatible<void>);
static_assert(!trivially_relocatible<const void>);
static_assert(!trivially_relocatible<int&>);
static_assert(!trivially_relocatible<const plain&>);
static_assert(!trivially_relocatible<int&&>);
static_assert(!trivially_relocatible<void()>);

// rejected: user-provided special members, directly or through subobjects
static_assert(!trivially_relocatible<user_move>);
static_assert(!trivially_relocatible<user_copy>);
static_assert(!trivially_relocatible<user_dtor>);
static_assert(!trivially_relocatible<holds_user_move>);
static_assert(!trivially_relocatible<derived_user_move>);
static_assert(!trivially_relocatible<user_move[2]>);
static_assert(!trivially_relocatible<virtual_base>);

// rejected: standard library types with user-provided special members
static_assert(!trivially_relocatible<std::string>);
static_assert(!trivially_relocatible<std::unique_ptr<int>>);
static_assert(!trivially_relocatible<std::shared_ptr<int>>);
static_assert(!trivially_relocatible<std::vector<int>>);
static_assert(!trivially_relocatible<holds_string>);

} // namespace

extern "C++" int test_concepts_trivially_relocatible() { return neutecs_test::result(); }
