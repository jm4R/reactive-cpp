#pragma once

#include <circle/reactive/signal.hpp>

#include <exception>
#include <initializer_list>
#include <memory>
#include <type_traits>
#include <utility>

namespace circle {

namespace detail {

struct tracking_state
{
    signal<>* source;
};

class lifetime_signal final : public signal<>
{
public:
    lifetime_signal() = default;
    // A lifetime belongs to an address, even when T's value moves.
    lifetime_signal(lifetime_signal&&) noexcept {}
    lifetime_signal& operator=(lifetime_signal&&) noexcept { return *this; }

    std::shared_ptr<tracking_state> observe()
    {
        if (ended_)
            return {};
        if (!state_)
            state_ = std::make_shared<tracking_state>(tracking_state{this});
        return state_;
    }

    bool ended() const noexcept { return ended_; }

    void notify()
    {
        // Public callbacks may synchronously change another binding input.
        invalidate_remaining();
        emit();
    }

    ~lifetime_signal() { invalidate_remaining(); }

    void invalidate_remaining() noexcept
    {
        expire();
        // A failed constructor has no owner to call notify(). Public callbacks
        // require a complete object, so only invalidate handles and bindings.
        if (connections_)
            connections_->invalidate_remaining();
    }

private:
    void expire() noexcept
    {
        ended_ = true;
        if (state_)
            state_->source = nullptr;
    }

    std::shared_ptr<tracking_state> state_;
    bool ended_{};
};

class tracking_from_this_tag
{
};

template <typename T>
concept tracking_from_this_enabled =
    std::is_base_of<tracking_from_this_tag, T>::value;

template <typename T>
struct obj_with_signal
{
    T obj_;
    lifetime_signal before_destroyed_;

    lifetime_signal& lifetime() noexcept { return before_destroyed_; }

    template <typename... Args>
    obj_with_signal(Args&&... args) : obj_{std::forward<Args>(args)...}
    {
    }
};

template <tracking_from_this_enabled T>
struct obj_with_signal<T>
{
    T obj_;

    lifetime_signal& lifetime() noexcept { return obj_.before_destroyed_; }

    template <typename... Args>
    obj_with_signal(Args&&... args) : obj_{std::forward<Args>(args)...}
    {
    }
};

template <typename T>
struct ptr_data
{
    std::shared_ptr<T> data_;
    lifetime_signal* before_destroyed_{};

    operator bool() const { return !!data_; }
};

template <typename T, typename... Args>
ptr_data<T> make_ptr_data(Args&&... args)
{
    auto ows =
        std::make_shared<obj_with_signal<T>>(std::forward<Args>(args)...);
    auto obj_ptr = std::shared_ptr<T>{ows, &ows->obj_}; // aliasing constructor
    return {std::move(obj_ptr), &ows->lifetime()};
}

} // namespace detail

template <typename T>
class ptr final
{
    template <typename T1>
    friend class tracking_ptr;

    template <typename T1, typename... Args>
    friend ptr<T1> make_ptr(Args&&... args);

    template <typename U>
    friend class ptr;

    detail::ptr_data<T> data_;

    bool dying() const noexcept
    {
        return data_ && data_.before_destroyed_->ended();
    }

    void check_transfer() const noexcept
    {
        if (dying())
            std::terminate();
    }

    template <typename U>
    static detail::ptr_data<T> take(ptr<U>& other) noexcept
    {
        other.check_transfer();
        return {std::move(other.data_.data_),
                std::exchange(other.data_.before_destroyed_, nullptr)};
    }

    void replace(detail::ptr_data<T> next) noexcept
    {
        if (data_)
            data_.before_destroyed_->notify();
        // Keep the old owner visible during notification, then commit the
        // replacement before ~T() can assign to this owner again.
        auto previous = std::exchange(data_, std::move(next));
    }

public:
    using value_type = T;

    ptr() = default;
    ptr(detail::ptr_data<T> ptr) : data_{std::move(ptr)} {}

    ~ptr()
    {
        check_transfer();
        if (data_)
        {
            replace({});
            if (data_) // ~T() repopulated a handle that is itself going away.
                std::terminate();
        }
    }

    ptr(const ptr& other) = delete;
    ptr& operator=(const ptr& other) = delete;

    ptr(ptr&& other) noexcept : data_{take(other)} {}
    ptr& operator=(ptr&& other) noexcept
    {
        if (this != &other)
        {
            check_transfer();
            replace(take(other));
        }
        return *this;
    }

    template <typename Derived>
        requires std::is_base_of_v<T, Derived>
    ptr(ptr<Derived>&& other) noexcept : data_{take(other)}
    {
    }

    template <typename Derived>
        requires std::is_base_of_v<T, Derived>
    ptr& operator=(ptr<Derived>&& other) noexcept
    {
        check_transfer();
        replace(take(other));
        return *this;
    }

    const signal<>& before_destroyed() const noexcept
    {
        assert(data_);
        return *data_.before_destroyed_;
    }

    void reset() noexcept
    {
        if (data_ && !dying())
            replace({});
    }

    void operator=(std::nullptr_t) noexcept { reset(); }

    T* get() const noexcept { return data_ ? data_.data_.get() : nullptr; }

    explicit operator bool() const noexcept { return !!data_; }

    T& operator*() const noexcept
    {
        assert(data_);
        return *get();
    }

    T* operator->() const noexcept
    {
        assert(data_);
        return get();
    }

    bool operator==(T* ptr) const noexcept { return ptr == data_.data_.get(); }
    bool operator!=(T* ptr) const noexcept { return ptr != data_.data_.get(); }
    bool operator==(std::nullptr_t) const noexcept { return !data_; }
    bool operator!=(std::nullptr_t) const noexcept { return !!data_; }

    template <typename T2>
    bool operator==(const ptr<T2>& other) const noexcept
    {
        return data_.data_ == other.data_.data_;
    }
    template <typename T2>
    bool operator!=(const ptr<T2>& other) const noexcept
    {
        return data_.data_ != other.data_.data_;
    }
};

// Inline owner. Observers must be invalidated before T's
// most-derived destructor starts, so T is a member rather than a base.
template <typename T>
class trackable final
{
    template <typename>
    friend class tracking_ptr;

    // A direct initializer_list constructor would treat {{"a", "b"}} as
    // one string constructed from two iterators, and {{}} as one element.
    template <typename E>
    struct list_argument
    {
        list_argument(std::initializer_list<E> values) : values(values) {}
        std::initializer_list<E> values;
    };

    mutable detail::obj_with_signal<T> storage_;

public:
    using value_type = T;

    template <typename... Args>
        requires requires(Args&&... args) { T{std::forward<Args>(args)...}; }
    explicit trackable(Args&&... args) : storage_{std::forward<Args>(args)...}
    {
    }

    template <typename U = T>
    explicit trackable(list_argument<typename U::value_type> list)
        requires requires { T{list.values}; }
        : storage_{list.values}
    {
    }

    trackable(const trackable&) = delete;
    trackable& operator=(const trackable&) = delete;
    trackable(trackable&&) = delete;
    trackable& operator=(trackable&&) = delete;

    ~trackable() { storage_.lifetime().notify(); }

    T* get() const noexcept { return std::addressof(storage_.obj_); }
    T& operator*() const noexcept { return *get(); }
    T* operator->() const noexcept { return get(); }

    const signal<>& before_destroyed() const noexcept
    {
        return storage_.lifetime();
    }
};

template <typename T>
class tracking_ptr
{
    T* ptr_{};
    std::shared_ptr<detail::tracking_state> state_;

    template <typename T2>
    friend class tracking_ptr;

public:
    using value_type = T;

    tracking_ptr() = default;
    tracking_ptr(std::nullptr_t) noexcept {}

    template <typename Y>
        requires std::is_convertible_v<Y*, T*>
    tracking_ptr(const ptr<Y>& src)
        : tracking_ptr{src.get(), src ? src.data_.before_destroyed_ : nullptr}
    {
    }

    template <typename Y>
        requires std::is_convertible_v<Y*, T*>
    tracking_ptr(const trackable<Y>& src)
        : tracking_ptr{src.get(), &src.storage_.lifetime()}
    {
    }

    template <typename Y>
    tracking_ptr(const trackable<Y>&&) = delete;

    template <typename Y>
        requires std::is_convertible_v<Y*, T*>
    tracking_ptr(const tracking_ptr<Y>& other) noexcept
        : ptr_{other.get()}, state_{other.state_}
    {
    }

    template <typename Y>
        requires std::is_convertible_v<Y*, T*>
    tracking_ptr(tracking_ptr<Y>&& other) noexcept
        : ptr_{other.get()}, state_{std::move(other.state_)}
    {
    }

private:
    template <class T2, class U>
    friend tracking_ptr<T2>
        static_pointer_cast(const tracking_ptr<U>& r) noexcept;
    template <typename T2>
    friend class enable_tracking_from_this;

    explicit tracking_ptr(T* ptr, detail::lifetime_signal* lifetime)
        : ptr_{ptr}, state_{lifetime ? lifetime->observe() : nullptr}
    {
    }

public:
    const signal<>& before_destroyed() const noexcept
    {
        assert(get());
        return *state_->source;
    }

    template <typename U>
    bool owner_equal(const tracking_ptr<U>& other) const noexcept
    {
        return state_ == other.state_;
    }

    explicit operator bool() const noexcept { return get() != nullptr; }
    bool operator==(T* ptr) const noexcept { return ptr == get(); }
    bool operator==(std::nullptr_t) const noexcept { return !get(); }

    template <typename T2>
    bool operator==(const ptr<T2>& other) const noexcept
    {
        return get() == other.get();
    }

    template <typename T2>
    bool operator==(const tracking_ptr<T2>& other) const noexcept
    {
        return get() == other.get();
    }

    T* operator->() const noexcept
    {
        assert(get());
        return get();
    }

    T& operator*() const noexcept
    {
        assert(get());
        return *get();
    }

    T* get() const noexcept
    {
        return state_ && state_->source ? ptr_ : nullptr;
    }
};

template <typename T>
tracking_ptr(const ptr<T>&) -> tracking_ptr<T>;

template <typename T>
tracking_ptr(const trackable<T>&) -> tracking_ptr<T>;

template <class T, class U>
tracking_ptr<T> static_pointer_cast(const tracking_ptr<U>& r) noexcept
{
    tracking_ptr<T> result;
    result.ptr_ = static_cast<T*>(r.get());
    result.state_ = r.state_;
    return result;
}

template <typename T>
class enable_tracking_from_this : public detail::tracking_from_this_tag
{
public:
    template <typename T2 = T>
    tracking_ptr<T2> tracking_from_this()
    {
        // The object must be owned by make_ptr or trackable.
        return tracking_ptr<T2>{static_cast<T2*>(this), &before_destroyed_};
    }

    template <typename T2>
    static tracking_ptr<T2> tracking_from(T2* value)
    {
        static_assert(detail::tracking_from_this_enabled<T2>);
        return tracking_ptr<T2>{static_cast<T2*>(value),
                                &value->before_destroyed_};
    }

protected:
    // A base destructor may need to release owned children before the
    // tracking base is destroyed during construction failure.
    void invalidate_tracking() noexcept
    {
        before_destroyed_.invalidate_remaining();
    }

private:
    template <typename T2>
    friend struct detail::obj_with_signal;

    detail::lifetime_signal before_destroyed_{};
};

template <typename T, typename... Args>
ptr<T> make_ptr(Args&&... args)
{
    return ptr<T>{detail::make_ptr_data<T>(std::forward<Args>(args)...)};
}

} // namespace circle