#pragma once

#include <circle/reactive/signal.hpp>

#include <functional>

namespace circle {

template <typename T>
class tracking_ptr;

template <typename T>
class ptr;
template <typename T>
class trackable;

namespace detail {

template <typename T, typename F, typename... Args>
class callable_binding;

template <typename T>
concept has_tracking_lifetime =
    std::is_same_v<std::remove_cv_t<T>, tracking_ptr<typename T::value_type>> ||
    std::is_same_v<std::remove_cv_t<T>, ptr<typename T::value_type>> ||
    std::is_same_v<std::remove_cv_t<T>, trackable<typename T::value_type>>;

template <typename T>
concept has_value_changing_signals = requires(T val) {
    { val.value_changing() } -> ::circle::is_signal;
    { val.value_changed() } -> ::circle::is_signal;
};

} // namespace detail

template <std::size_t N>
class observer
{
    template <typename T, typename F, typename... Args>
    friend class detail::callable_binding;

    template <bool Binding, typename Ready, typename... LArgs>
    observer(std::bool_constant<Binding>, bool enabled, Ready ready,
             LArgs&... props)
        : changing_connections_{(enabled ? connect_changing(props, ready)
                                         : connection{})...},
          changed_connections_{
              (enabled ? connect_changed(props, ready) : connection{})...},
          destroyed_connections_{
              (enabled ? connect_destroyed<Binding>(props) : connection{})...}
    {
    }

public:
    template <typename... LArgs>
    observer(LArgs&... props)
        : observer(std::false_type{}, true, [] { return true; }, props...)
    {
    }

    observer(const observer&) = delete;
    observer& operator=(const observer&) = delete;
    observer(observer&& other) = delete;
    observer& operator=(observer&&) = delete;

    void set_changing_callback(std::function<void()> callback)
    {
        changing_callback_ = std::move(callback);
    }

    void set_changed_callback(std::function<void()> callback)
    {
        changed_callback_ = std::move(callback);
    }

    void set_destroyed_callback(std::function<void()> callback)
    {
        destroyed_callback_ = std::move(callback);
    }

private:
    template <typename T, typename Ready>
    connection connect_changing(T& p, Ready ready)
    {
        if constexpr (detail::has_value_changing_signals<T>)
        {
            return p.value_changing().connect([this, ready] {
                if (ready())
                    on_changing();
            });
        }
        else
        {
            return connection{};
        }
    }

    template <typename T, typename Ready>
    connection connect_changed(T& p, Ready ready)
    {
        if constexpr (detail::has_value_changing_signals<T>)
        {
            return p.value_changed().connect([this, ready] {
                if (ready())
                    on_changed();
            });
        }
        else
        {
            return connection{};
        }
    }

    template <bool Binding, typename T>
    connection connect_destroyed(T& p)
    {
        if constexpr (Binding && detail::has_tracking_lifetime<T>)
            return p.before_destroyed().connect_invalidation(
                [this] { on_destroyed(); });
        else
            return p.before_destroyed().connect(&observer::on_destroyed, this);
    }

    void on_changing()
    {
        if (changing_callback_)
            changing_callback_();
    }

    void on_changed()
    {
        if (changed_callback_)
            changed_callback_();
    }

    void on_destroyed()
    {
        if (destroyed_callback_)
            destroyed_callback_();
    }

private:
    std::function<void()> changing_callback_;
    std::function<void()> changed_callback_;
    std::function<void()> destroyed_callback_;
    // be aware: https://gcc.gnu.org/bugzilla/show_bug.cgi?id=80438
    static_assert(N != 0, "Can't create empty observer");
    scoped_connection changing_connections_[N];
    scoped_connection changed_connections_[N];
    scoped_connection destroyed_connections_[N];
};

template <typename... Args>
observer(Args&...) -> observer<sizeof...(Args)>;

} // namespace circle