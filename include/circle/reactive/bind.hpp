#pragma once

#include <circle/reactive/observer.hpp>
#include <circle/reactive/property.hpp>
#include <circle/reactive/ptr.hpp>

#include <concepts>
#include <functional>
#include <memory>
#include <stdexcept>
#include <tuple>
#include <type_traits>
#include <utility>

namespace circle {

namespace detail {

template <typename T>
struct deref_impl<::circle::property<T>>
{
    using property_type = ::circle::property<T>;
    using value_type = typename property_type::value_type;

    deref_impl(const property_type& v) : ptr_{v} {}
    property_ref<value_type> ptr_;
    operator const value_type&() { return *ptr_; }
};

template <typename T>
struct deref_impl<property_view<T>> : private deref_impl<property<T>>
{
    using deref_impl<property<T>>::operator const T&;

    explicit deref_impl(const property_view<T>& view)
        : deref_impl<property<T>>{view.source_}
    {
    }
};

template <typename T, typename Owner>
struct deref_impl<readonly_property<T, Owner>> : deref_impl<property_view<T>>
{
    explicit deref_impl(const readonly_property<T, Owner>& source)
        : deref_impl<property_view<T>>{static_cast<property_view<T>>(source)}
    {
    }
};

template <typename T>
struct deref_impl<::circle::property_ref<T>>
{
    using property_type = ::circle::property_ref<T>;
    using value_type = typename property_type::value_type;

    deref_impl(const property_type& v) : ptr_{v} {}
    property_ref<value_type> ptr_;
    operator const value_type&() { return *ptr_; }
};

template <has_tracking_lifetime P>
struct deref_impl<P>
{
    using value_type = typename P::value_type;

    deref_impl(const P& v) : ptr_{v} {}
    tracking_ptr<value_type> ptr_;
    operator const value_type&() { return *ptr_; }
};

template <typename T>
using deref = deref_impl<std::remove_cv_t<T>>;

template <typename T>
using tt = typename std::remove_reference_t<T>::value_type;

} // namespace detail

namespace detail {
template <typename T, typename F, typename... Args>
class callable_binding : public value_provider<T>
{
public:
    callable_binding(Args&... props, F f)
        : arguments_{detail::deref<Args>{props}...},
          function_{std::move(f)},
          observer_{std::true_type{}, ready(), [this] { return ready(); },
                    props...}
    {
        observer_.set_destroyed_callback([this] {
            valid_ = false;
            if (before_invalid_)
                before_invalid_();
        });
    }

    ~callable_binding() override = default;

    callable_binding(callable_binding&&) = delete;
    callable_binding& operator=(callable_binding&&) = delete;

    callable_binding(const callable_binding&) = delete;
    callable_binding& operator=(const callable_binding&) = delete;

public:
    void set_updating_callback(std::function<void()> clb) override
    {
        observer_.set_changing_callback(std::move(clb));
    }
    void set_updated_callback(std::function<void()> clb) override
    {
        observer_.set_changed_callback(std::move(clb));
    }
    void set_before_invalid_callback(std::function<void()> clb) override
    {
        if (clb && !ready())
            clb();
        else
            before_invalid_ = std::move(clb);
    }
    T get() override
    {
        if (!ready())
            throw std::logic_error("binding dependency has expired");
        return std::apply(
            [this](auto&... args) {
                return std::invoke(
                    std::as_const(function_),
                    static_cast<const detail::tt<Args>&>(args)...);
            },
            arguments_);
    }

private:
    // Handles expire together, but a preceding invalidation callback may
    // change another input before this binding gets its own notification.
    bool ready() const noexcept
    {
        if (!valid_)
            return false;
        if constexpr ((has_tracking_lifetime<Args> || ...))
            return std::apply(
                [](const auto&... args) { return (alive<Args>(args) && ...); },
                arguments_);
        return true;
    }

    template <typename Arg>
    static bool alive(const detail::deref<Arg>& arg) noexcept
    {
        if constexpr (has_tracking_lifetime<Arg>)
            return bool(arg.ptr_);
        return true;
    }

    std::tuple<detail::deref<Args>...> arguments_;
    [[no_unique_address]] F function_;
    bool valid_{true};
    observer<sizeof...(Args)> observer_;
    std::function<void()> before_invalid_;
};

} // namespace detail

template <typename T, typename... Args>
using binding =
    detail::callable_binding<T, T (*)(const detail::tt<Args>&...), Args...>;

template <typename T, typename... Args>
using binding_ptr = std::unique_ptr<binding<T, Args...>>;

// Only props trigger updates. Captured references must outlive the binding.
template <typename F, typename... Args>
    requires std::invocable<const F&, const detail::tt<Args>&...>
inline auto make_binding(F f, Args&... props)
{
    using R = std::remove_cvref_t<
        std::invoke_result_t<const F&, const detail::tt<Args>&...>>;
    using provider = detail::callable_binding<R, F, Args...>;
    return value_provider_ptr<R>{
        std::make_unique<provider>(props..., std::move(f))};
}

// workaround for old msvc preprocessor:
// https://stackoverflow.com/questions/5134523/msvc-doesnt-expand-va-args-correctly
#define CIRCLE_MSVC_EXP(x) x

// clang-format off
#define CIRCLE_FO_0(f, last)
#define CIRCLE_FO_1(f, last, x) last(x)
#define CIRCLE_FO_2(f, last, x, ...) f(x)   CIRCLE_MSVC_EXP(CIRCLE_FO_1(f, last, __VA_ARGS__))
#define CIRCLE_FO_3(f, last, x, ...) f(x),  CIRCLE_MSVC_EXP(CIRCLE_FO_2(f, last, __VA_ARGS__))
#define CIRCLE_FO_4(f, last, x, ...) f(x),  CIRCLE_MSVC_EXP(CIRCLE_FO_3(f, last, __VA_ARGS__))
#define CIRCLE_FO_5(f, last, x, ...) f(x),  CIRCLE_MSVC_EXP(CIRCLE_FO_4(f, last, __VA_ARGS__))
#define CIRCLE_FO_6(f, last, x, ...) f(x),  CIRCLE_MSVC_EXP(CIRCLE_FO_5(f, last, __VA_ARGS__))
#define CIRCLE_FO_7(f, last, x, ...) f(x),  CIRCLE_MSVC_EXP(CIRCLE_FO_6(f, last, __VA_ARGS__))
#define CIRCLE_FO_8(f, last, x, ...) f(x),  CIRCLE_MSVC_EXP(CIRCLE_FO_7(f, last, __VA_ARGS__))
#define CIRCLE_FO_9(f, last, x, ...) f(x),  CIRCLE_MSVC_EXP(CIRCLE_FO_8(f, last, __VA_ARGS__))
#define CIRCLE_FO_10(f, last, x, ...) f(x), CIRCLE_MSVC_EXP(CIRCLE_FO_9(f, last, __VA_ARGS__))
#define CIRCLE_FO_11(f, last, x, ...) f(x), CIRCLE_MSVC_EXP(CIRCLE_FO_10(f, last, __VA_ARGS__))
#define CIRCLE_FO_12(f, last, x, ...) f(x), CIRCLE_MSVC_EXP(CIRCLE_FO_11(f, last, __VA_ARGS__))
#define CIRCLE_FO_13(f, last, x, ...) f(x), CIRCLE_MSVC_EXP(CIRCLE_FO_12(f, last, __VA_ARGS__))
#define CIRCLE_FO_14(f, last, x, ...) f(x), CIRCLE_MSVC_EXP(CIRCLE_FO_13(f, last, __VA_ARGS__))
#define CIRCLE_FO_15(f, last, x, ...) f(x), CIRCLE_MSVC_EXP(CIRCLE_FO_14(f, last, __VA_ARGS__))

#define CIRCLE_FE_0(f, last)
#define CIRCLE_FE_1(f, last, x) last(x)
#define CIRCLE_FE_2(f, last, x, ...) f(x)  CIRCLE_MSVC_EXP(CIRCLE_FE_1(f, last, __VA_ARGS__))
#define CIRCLE_FE_3(f, last, x, ...) f(x)  CIRCLE_MSVC_EXP(CIRCLE_FE_2(f, last, __VA_ARGS__))
#define CIRCLE_FE_4(f, last, x, ...) f(x)  CIRCLE_MSVC_EXP(CIRCLE_FE_3(f, last, __VA_ARGS__))
#define CIRCLE_FE_5(f, last, x, ...) f(x)  CIRCLE_MSVC_EXP(CIRCLE_FE_4(f, last, __VA_ARGS__))
#define CIRCLE_FE_6(f, last, x, ...) f(x)  CIRCLE_MSVC_EXP(CIRCLE_FE_5(f, last, __VA_ARGS__))
#define CIRCLE_FE_7(f, last, x, ...) f(x)  CIRCLE_MSVC_EXP(CIRCLE_FE_6(f, last, __VA_ARGS__))
#define CIRCLE_FE_8(f, last, x, ...) f(x)  CIRCLE_MSVC_EXP(CIRCLE_FE_7(f, last, __VA_ARGS__))
#define CIRCLE_FE_9(f, last, x, ...) f(x)  CIRCLE_MSVC_EXP(CIRCLE_FE_8(f, last, __VA_ARGS__))
#define CIRCLE_FE_10(f, last, x, ...) f(x) CIRCLE_MSVC_EXP(CIRCLE_FE_9(f, last, __VA_ARGS__))
#define CIRCLE_FE_11(f, last, x, ...) f(x) CIRCLE_MSVC_EXP(CIRCLE_FE_10(f, last, __VA_ARGS__))
#define CIRCLE_FE_12(f, last, x, ...) f(x) CIRCLE_MSVC_EXP(CIRCLE_FE_11(f, last, __VA_ARGS__))
#define CIRCLE_FE_13(f, last, x, ...) f(x) CIRCLE_MSVC_EXP(CIRCLE_FE_12(f, last, __VA_ARGS__))
#define CIRCLE_FE_14(f, last, x, ...) f(x) CIRCLE_MSVC_EXP(CIRCLE_FE_13(f, last, __VA_ARGS__))
#define CIRCLE_FE_15(f, last, x, ...) f(x) CIRCLE_MSVC_EXP(CIRCLE_FE_14(f, last, __VA_ARGS__))
// clang-format on

#define CIRCLE_MATCH_ARGS(ign0, ign1, ign2, ign3, ign4, ign5, ign6, ign7,      \
                          ign8, ign9, ign10, ign11, ign12, ign13, ign14,       \
                          ign15, name, ...)                                    \
    name

#define CIRCLE_FOLD(action, last, ...)                                         \
    CIRCLE_MSVC_EXP(CIRCLE_MATCH_ARGS(                                         \
        _0, __VA_ARGS__, CIRCLE_FO_15, CIRCLE_FO_14, CIRCLE_FO_13,             \
        CIRCLE_FO_12, CIRCLE_FO_11, CIRCLE_FO_10, CIRCLE_FO_9, CIRCLE_FO_8,    \
        CIRCLE_FO_7, CIRCLE_FO_6, CIRCLE_FO_5, CIRCLE_FO_4, CIRCLE_FO_3,       \
        CIRCLE_FO_2, CIRCLE_FO_1, CIRCLE_FO_0)(action, last, __VA_ARGS__))

#define CIRCLE_FOR_EACH(action, last, ...)                                     \
    CIRCLE_MSVC_EXP(CIRCLE_MATCH_ARGS(                                         \
        _0, __VA_ARGS__, CIRCLE_FE_15, CIRCLE_FE_14, CIRCLE_FE_13,             \
        CIRCLE_FE_12, CIRCLE_FE_11, CIRCLE_FE_10, CIRCLE_FE_9, CIRCLE_FE_8,    \
        CIRCLE_FE_7, CIRCLE_FE_6, CIRCLE_FE_5, CIRCLE_FE_4, CIRCLE_FE_3,       \
        CIRCLE_FE_2, CIRCLE_FE_1, CIRCLE_FE_0)(action, last, __VA_ARGS__))

#define CIRCLE_IGNORE(x)
#define CIRCLE_IDENTITY(x) x
#define CIRCLE_ADD_PARAM(x) , x

#define CIRCLE_TAKE_VALUE2(val, name) val
#define CIRCLE_TAKE_VALUE1(tuple) CIRCLE_TAKE_VALUE2 tuple
#define CIRCLE_TAKE_VALUES(...)                                                \
    CIRCLE_FOLD(CIRCLE_TAKE_VALUE1, CIRCLE_IGNORE, __VA_ARGS__)

#define CIRCLE_DECLTYPE_ARG2(val, name)                                        \
    const typename ::circle::detail::tt<decltype(val)>& name
#define CIRCLE_DECLTYPE_ARG1(tuple) CIRCLE_DECLTYPE_ARG2 tuple
#define CIRCLE_DECLTYPE_ARGS(...)                                              \
    CIRCLE_FOLD(CIRCLE_DECLTYPE_ARG1, CIRCLE_IGNORE, __VA_ARGS__)

#define CIRCLE_GET_LAST(...)                                                   \
    CIRCLE_FOR_EACH(CIRCLE_IGNORE, CIRCLE_IDENTITY, __VA_ARGS__)

#define BIND_IMPL(...)                                                         \
    ::circle::make_binding(                                                    \
        +[](CIRCLE_DECLTYPE_ARGS(__VA_ARGS__)) {                               \
            return CIRCLE_GET_LAST(__VA_ARGS__);                               \
        },                                                                     \
        CIRCLE_TAKE_VALUES(__VA_ARGS__))

#define CIRCLE_UNPACK_IF_PAIR(x, y) x, y
#define CIRCLE_CHOOSE_FOR_TUPLE_IMPL(arg1, arg2_or_tuple_macro,                \
                                     tuple_or_non_tuple_macro, ...)            \
    tuple_or_non_tuple_macro
#define CIRCLE_CHOOSE_FOR_TUPLE(...)                                           \
    CIRCLE_MSVC_EXP(CIRCLE_CHOOSE_FOR_TUPLE_IMPL(__VA_ARGS__))
#define CIRCLE_IF_TUPLE(v, tuple_macro, non_tuple_macro)                       \
    CIRCLE_CHOOSE_FOR_TUPLE(CIRCLE_UNPACK_IF_PAIR v, tuple_macro,              \
                            non_tuple_macro, 0)                                \
    (v)

#define CIRCLE_MAKE_IDENTITY_TUPLE(x) (x, x)
#define CIRCLE_MAKE_TUPLES(x)                                                  \
    CIRCLE_IF_TUPLE(x, CIRCLE_IDENTITY, CIRCLE_MAKE_IDENTITY_TUPLE)
#define BIND(...)                                                              \
    BIND_IMPL(CIRCLE_FOLD(CIRCLE_MAKE_TUPLES, CIRCLE_ADD_PARAM, __VA_ARGS__))
#define BIND_EQ(x) BIND((x, n), n)

/* BIND macro resolution steps:
 *
 * -example:
 * BIND(arg1, (arg2, name2), expr)
 *
 * - BIND expands to:
 * BIND_IMPL(
 *   CIRCLE_FOLD(CIRCLE_MAKE_TUPLES, CIRCLE_ADD_PARAM, arg1, (arg2, name2),
 *               expr)
 * )
 *
 * - CIRCLE_FOLD & CIRCLE_MAKE_TUPLES expands to:
 * BIND_IMPL(
 *   CIRCLE_IF_TUPLE(arg1, CIRCLE_IDENTITY, CIRCLE_MAKE_IDENTITY_TUPLE),
 *   CIRCLE_IF_TUPLE((arg2, name2), CIRCLE_IDENTITY,
 *                   CIRCLE_MAKE_IDENTITY_TUPLE),
 *   expr
 * )
 *
 * - CIRCLE_IF_TUPLE expands to:
 * BIND_IMPL(
 *   CIRCLE_CHOOSE_FOR_TUPLE(
 *     CIRCLE_UNPACK_IF_PAIR arg1,
 *     CIRCLE_IDENTITY,
 *     CIRCLE_MAKE_IDENTITY_TUPLE,
 *     0
 *   )(arg1),
 *   CIRCLE_CHOOSE_FOR_TUPLE(
 *     CIRCLE_UNPACK_IF_PAIR(arg2, name2),
 *     CIRCLE_IDENTITY,
 *     CIRCLE_MAKE_IDENTITY_TUPLE,
 *     0
 *   )((arg2, name2)),
 *   expr
 * )
 *
 * - CIRCLE_UNPACK_IF_PAIR expands to:
 * BIND_IMPL(
 *   CIRCLE_CHOOSE_FOR_TUPLE(
 *     CIRCLE_UNPACK_IF_PAIR arg1,
 *     CIRCLE_IDENTITY,
 *     CIRCLE_MAKE_IDENTITY_TUPLE,
 *     0
 *   )(arg1),
 *   CIRCLE_CHOOSE_FOR_TUPLE(
 *     arg2,
 *     name2,
 *     CIRCLE_IDENTITY,
 *     CIRCLE_MAKE_IDENTITY_TUPLE,
 *     0
 *   )((arg2, name2)),
 *   expr
 * )
 *
 * - CIRCLE_CHOOSE_FOR_TUPLE expands to:
 * BIND_IMPL(
 *   CIRCLE_MAKE_IDENTITY_TUPLE (arg1),
 *   CIRCLE_IDENTITY((arg2, name2)),
 *   expr
 * )
 *
 * - CIRCLE_MAKE_IDENTITY_TUPLE & CIRCLE_IDENTITY expands to:
 * BIND_IMPL(
 *   (arg1, arg1),
 *   (arg2, name2),
 *   expr
 * )
 *
 * - BIND_IMPL expands to:
 * make_binding(
 *   +[]
 *   (
 *     const typename detail::tt<decltype(arg1)>& arg1,
 *     const typename detail::tt<decltype(arg2)>& name2
 *   )
 *   {
 *     return expr;
 *   },
 *   arg1,
 *   arg2
 * );
 *
 * */
} // namespace circle
