#pragma once

#include <circle/reactive/bind.hpp>
#include <circle/reactive/property.hpp>

#include <concepts>
#include <tuple>
#include <type_traits>
#include <utility>

namespace circle {

template <typename T>
class property_view;

namespace detail {
template <typename T>
class property_view_signal
{
public:
    explicit property_view_signal(const signal<property<T>&>& source)
        : source_{source}
    {
    }

    template <typename F, typename... Args>
    connection connect(F&& callback, Args... args) const
    {
        return source_.connect(
            [callback = std::forward<F>(callback),
             arguments = std::make_tuple(std::move(args)...)](
                const property<T>& source) mutable {
                const property_view<T> view{source};
                std::apply(
                    [&](auto&... arguments) {
                        detail::invoke(callback, arguments..., view);
                    },
                    arguments);
            });
    }

    template <typename F>
    connection operator+=(F&& callback) const
    {
        return connect(std::forward<F>(callback));
    }

private:
    const signal<property<T>&>& source_;
};
} // namespace detail

template <typename T>
struct is_any_signal<detail::property_view_signal<T>> : std::true_type
{
};

namespace detail {
template <typename T, typename Derived>
class property_reader
{
    friend Derived;
    property_reader() = default;
    property_reader(const property_reader&) = default;
    ~property_reader() = default;

    constexpr const property<T>& source() const noexcept
    {
        return static_cast<const Derived&>(*this).source_;
    }

public:
    using value_type = T;

    constexpr const T& get() const noexcept { return source().get(); }
    constexpr const T& operator*() const noexcept { return get(); }
    constexpr const T* operator->() const noexcept { return &get(); }
    constexpr operator const T&() const noexcept { return get(); }

    auto value_changing() const
    {
        return detail::property_view_signal<T>{source().value_changing()};
    }
    auto value_changed() const
    {
        return detail::property_view_signal<T>{source().value_changed()};
    }
    auto before_destroyed() const
    {
        return detail::property_view_signal<T>{source().before_destroyed()};
    }

    template <typename F, typename... Args>
    connection connect(F&& callback, Args... args) const
    {
        auto slot = [callback = std::forward<F>(callback),
                     arguments = std::make_tuple(std::move(args)...)](
                        const property_view<T>& value) mutable {
            std::apply(
                [&](auto&... arguments) {
                    detail::invoke(callback, arguments..., value);
                },
                arguments);
        };
        property_ref<T> source{this->source()};
        bool alive = true;
        scoped_connection destruction =
            source.before_destroyed().connect([&] { alive = false; });
        slot(property_view<T>{this->source()});
        if (!alive)
        {
            return {};
        }
        return detail::property_view_signal<T>{source.value_changed()}.connect(
            std::move(slot));
    }

    template <typename F>
    void operator|=(F&& callback) const
    {
        connect(std::forward<F>(callback));
    }

    friend constexpr bool operator==(const Derived& left, const Derived& right)
    {
        return left.get() == right.get();
    }

    friend constexpr bool operator==(const Derived& left,
                                     const property<T>& right)
    {
        return left.get() == right.get();
    }

    template <std::convertible_to<T> U>
    friend constexpr bool operator==(const Derived& left, const U& right)
    {
        return left.get() == right;
    }
};
} // namespace detail

template <typename T>
class property_view : public detail::property_reader<T, property_view<T>>
{
public:
    explicit property_view(const property<T>& source) noexcept : source_{source}
    {
    }
    property_view(const property<T>&&) = delete;

private:
    friend class detail::property_reader<T, property_view<T>>;
    friend struct detail::deref_impl<property_view<T>>;
    const property<T>& source_;
};

template <typename T, typename Owner>
class read_only_property final
    : public detail::property_reader<T, read_only_property<T, Owner>>
{
public:
    read_only_property() = default;
    explicit read_only_property(T value) : source_{std::move(value)} {}
    read_only_property(const read_only_property&) = delete;
    read_only_property& operator=(const read_only_property&) = delete;

    operator property_view<T>() const& noexcept
    {
        return property_view<T>{source_};
    }
    operator property_view<T>() const&& = delete;

private:
    friend Owner;
    friend class detail::property_reader<T, read_only_property>;
    bool set(const T& value) { return source_.assign(value); }
    bool set(T&& value) { return source_.assign(std::move(value)); }
    bool set(value_provider_ptr<T> provider)
    {
        return source_.assign(std::move(provider));
    }

    property<T> source_;
};

namespace detail {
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
struct deref_impl<read_only_property<T, Owner>> : deref_impl<property_view<T>>
{
    explicit deref_impl(const read_only_property<T, Owner>& source)
        : deref_impl<property_view<T>>{static_cast<property_view<T>>(source)}
    {
    }
};
} // namespace detail
} // namespace circle
