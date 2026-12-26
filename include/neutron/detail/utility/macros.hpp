// IWYU pragma: private
#pragma once

// NOLINTBEGIN(cppcoreguidelines-macro-usage)

// Only macros: the headers of neutron include this one in every mode,
// including the importers of the `neutron` module, which must not see any
// declaration of the standard library before `import std;`.
#if defined(__i386__) || defined(__x86_64__) || defined(_M_IX86) ||            \
    defined(_M_X64)
    #define ATOM_TARGET_X86
#elif defined(__arm__) || defined(__aarch64__) || defined(__arm64ec__)
    #define ATOM_TARGET_ARM
#else
    #error "not supported yet"
#endif

#include <version>

// Modules

/// @brief Exports a declaration from the `neutron` module.
///
/// `ATOM_BUILDING_MODULE` is defined only by the module interface unit of
/// neutron, which also provides the standard library through `import std;`.
/// Every other declaration of neutron is internal to the module.
#ifdef ATOM_BUILDING_MODULE
    #define ATOM_EXPORT export
#else
    #define ATOM_EXPORT
#endif

// Compiler-specific function name macros

#ifdef _MSC_VER
    #define ATOM_FUNCNAME __FUNCSIG__         ///< MSVC function signature macro
#else
    #define ATOM_FUNCNAME __PRETTY_FUNCTION__ ///< GCC/Clang function name macro
#endif

#ifndef ATOM_HAS_BUILTIN
    #if defined(__has_builtin)
        #define ATOM_HAS_BUILTIN(x) __has_builtin(x)
    #else
        #define ATOM_HAS_BUILTIN(x) 0
    #endif
#endif

#ifndef ATOM_HAS_FEATURE
    #ifndef __has_feature
        #define ATOM_HAS_FEATURE(x) 0
    #else
        #define ATOM_HAS_FEATURE(x) __has_feature(x)
    #endif
#endif

#ifndef ATOM_NO_UNIQUE_ADDR
    #ifdef _MSC_VER
        #define ATOM_NO_UNIQUE_ADDR [[msvc::no_unique_address]]
    #else
        #define ATOM_NO_UNIQUE_ADDR [[no_unique_address]]
    #endif
#endif

#ifndef ATOM_EMPTY_BASES
    #ifdef _MSC_VER
        #define ATOM_EMPTY_BASES __declspec(empty_bases)
    #else
        #define ATOM_EMPTY_BASES
    #endif
#endif

// C++ standard version detection

#ifndef ATOM_MSVC_HAS_CXX
    #ifdef _MSC_VER
        #define ATOM_MSVC_HAS_CXX(version) _HAS_CXX##version
    #else
        #define ATOM_MSVC_HAS_CXX(version) 0
    #endif
#endif

#ifndef ATOM_HAS_CXX20
    #if __cplusplus > 201703L || ATOM_MSVC_HAS_CXX(20)
        #define ATOM_HAS_CXX20 1 ///< C++20 supported
    #else
        #error "this library is based on c++20"
    #endif
#endif

#ifndef ATOM_HAS_CXX23
    #if (ATOM_HAS_CXX20 && __cplusplus > 202002L) || ATOM_MSVC_HAS_CXX(23)
        #define ATOM_HAS_CXX23 1 ///< C++23 supported
    #else
        #define ATOM_HAS_CXX23 0 ///< C++23 not supported
    #endif
#endif

#ifndef ATOM_HAS_CXX26
    #if (ATOM_HAS_CXX23 && __cplusplus > 202302L) || ATOM_MSVC_HAS_CXX(26)
        #define ATOM_HAS_CXX26 1 ///< C++26 supported
    #else
        #define ATOM_HAS_CXX26 0 ///< C++26 not supported
    #endif
#endif

// Constexpr macros per C++ standard

#ifndef ATOM_CONSTEXPR_SINCE_CXX20
    #if ATOM_HAS_CXX20
        #define ATOM_CONSTEXPR_SINCE_CXX20 constexpr ///< C++20 constexpr
    #else
        #define ATOM_CONSTEXPR_SINCE_CXX20 ///< Empty for older standards
    #endif
#endif

#ifndef ATOM_CONSTEXPR_SINCE_CXX23
    #if ATOM_HAS_CXX23
        #define ATOM_CONSTEXPR_SINCE_CXX23 constexpr ///< C++23 constexpr
    #else
        #define ATOM_CONSTEXPR_SINCE_CXX23 ///< Empty for older standards
    #endif
#endif

#ifndef ATOM_CONSTEXPR_SINCE_CXX26
    #if ATOM_HAS_CXX26
        #define ATOM_CONSTEXPR_SINCE_CXX26 constexpr ///< C++26 constexpr
    #else
        #define ATOM_CONSTEXPR_SINCE_CXX26 ///< Empty for older standards
    #endif
#endif

// Static keyword for C++23
#ifndef ATOM_STATIC_SINCE_CXX23
    #if ATOM_HAS_CXX23
        #define ATOM_STATIC_SINCE_CXX23 static ///< C++23 static
    #else
        #define ATOM_STATIC_SINCE_CXX23        ///< Empty for older standards
    #endif
#endif

// [[nodiscard]] attribute support
#ifndef ATOM_NODISCARD
    #if defined(__has_cpp_attribute) && __has_cpp_attribute(nodiscard)
        #define ATOM_NODISCARD nodiscard
    #else
        #define ATOM_NODISCARD
    #endif
#endif

#ifndef ATOM_HAS_INDETERMINATE
    #if defined(__has_cpp_attribute) &&                                        \
        __has_cpp_attribute(indeterminate) > 202303L
        #define ATOM_HAS_INDETERMINATE 1
    #else
        #define ATOM_HAS_INDETERMINATE 0
    #endif
#endif

#ifndef ATOM_NORETURN
    #if defined(__has_cpp_attribute) && __has_cpp_attribute(noreturn)
        #define ATOM_NORETURN [[noreturn]]
    #else
        #define ATOM_NORETURN
    #endif
#endif

#ifndef ATOM_INDETERMINATE
    #if HAS_INDETERMINATE
        #define ATOM_INDETERMINATE [[indeterminate]]
    #else
        #define ATOM_INDETERMINATE
    #endif
#endif

#ifndef ATOM_CONST_EVALUATED
    #if __cplusplus >= 202302L
        #define ATOM_CONST_EVALUATED consteval
    #else
        #define ATOM_CONST_EVALUATED (std::is_constant_evaluated())
    #endif
#endif

#ifndef ATOM_DEPRECATED_SINCE_CXX26
    #if ATOM_HAS_CXX26
        #define ATOM_DEPRECATED_SINCE_CXX26 [[deprecated]]
    #else
        #define ATOM_DEPRECATED_SINCE_CXX26
    #endif
#endif

#ifndef ATOM_HAS_REFLECTION
    // The compiler feature alone is not enough: a reflection-enabled
    // compiler may be paired with a standard library that does not ship
    // <meta> (e.g. clang-p2996 with libstdc++).
    #if (                                                                      \
        (defined(__cpp_lib_reflection) && __cpp_lib_reflection >= 202506L) ||  \
        (ATOM_HAS_FEATURE(reflection) && __cplusplus > 202302L)) &&            \
        __has_include(<meta>)
        #define ATOM_HAS_REFLECTION 1
    #else
        #define ATOM_HAS_REFLECTION 0
    #endif
#endif

#ifndef ATOM_ENABLE_EXCEPTIONS
    #if _MSC_VER
        #include <vcruntime.h> // for _HAS_EXCEPTIONS
    #endif
    #if defined(__cpp_exceptions) || defined(__EXCEPTIONS) || (_HAS_EXCEPTIONS)
        #define ATOM_ENABLE_EXCEPTIONS 1
    #else
        #define ATOM_ENABLE_EXCEPTIONS 0
    #endif
#endif

#if ATOM_ENABLE_EXCEPTIONS
    #define ATOM_TRY try
    #define ATOM_CATCH(...) catch (__VA_ARGS__)
    #define ATOM_RETHROW throw
#else
    #define ATOM_TRY
    #define ATOM_CATCH(...) if (false)
    #define ATOM_RETHROW
#endif

#ifndef ATOM_RESTRICT
    #if defined(__GNUC__) || defined(__clang__) || defined(__INTEL_COMPILER)
        #define ATOM_RESTRICT __restrict__
    #elif defined(_MSC_VER)
        #define ATOM_RESTRICT __restrict
    #else
        #define ATOM_RESTRICT
    #endif
#endif

#if defined(NDEBUG)
    #define ATOM_DEBUG_MODE 0
#else
    #define ATOM_DEBUG_MODE 1
#endif

#ifndef ATOM_ASSUME
    #if ATOM_DEBUG_MODE
        #define ATOM_ASSUME(expr)
    #else
        #ifdef _MSC_VER
            #define ATOM_ASSUME(expr) __assume(expr)
        #elif defined(__clang__)
            #define ATOM_ASSUME(expr) __builtin_assume(expr)
        #elif defined(__GNUC__)
            #define ATOM_ASSUME(expr) __attribute__((assume(expr)))
        #else
            #define ATOM_ASSUME(expr)
        #endif
    #endif
#endif

#ifndef ATOM_ASSERT
    #if ATOM_DEBUG_MODE
        #include <cassert>
        #define ATOM_ASSERT(expr) assert(expr)
    #else
        #define ATOM_ASSERT(expr)
    #endif
#endif

#ifndef ATOM_ATTRS
// NOLINTNEXTLINE
    #define ATOM_ATTRS(...) [[__VA_ARGS__]]
#endif

#ifndef ATOM_ALWAYS_INLINE
    #ifdef _MSC_VER
        #define ATOM_ALWAYS_INLINE msvc::forceinline
    #elif defined(__clang__)
        #define ATOM_ALWAYS_INLINE clang::always_inline
    #elif defined(__GNUC__)
        #define ATOM_ALWAYS_INLINE gnu::always_inline
    #else
        #define ATOM_ALWAYS_INLINE
    #endif
#endif

#ifndef ATOM_NOINLINE
    #ifdef _MSC_VER
        #define ATOM_NOINLINE msvc::noinline
    #elif defined(__clang__)
        #define ATOM_NOINLINE clang::noinline
    #elif defined(__GNUC__)
        #define ATOM_NOINLINE gnu::noinline
    #else
        #define ATOM_NOINLINE
    #endif
#endif

#ifndef ATOM_NODEBUG
    #ifdef _MSC_VER
        #define ATOM_NODEBUG
    #elif defined(__clang__)
        #define ATOM_NODEBUG gnu::nodebug
    #elif defined(__GNUC__)
        #define ATOM_NODEBUG gnu::artificial
    #else
        #define ATOM_NODEBUG
    #endif
#endif

#ifndef ATOM_LITERAL
// NOLINTNEXTLINE
    #define ATOM_LITERAL(text) /* clang-format off */ text /* clang-format on */
#endif

// NOLINTEND(cppcoreguidelines-macro-usage)
