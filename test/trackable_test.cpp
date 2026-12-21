#include <circle/reactive/bind.hpp>

#include <catch2/catch_test_macros.hpp>

#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <vector>

using namespace circle;

namespace {
struct model
{
    virtual ~model() = default;
    virtual int size() const = 0;
};

struct rows final : model
{
    rows(tracking_ptr<model>& observer, bool& invalidated)
        : observer{observer}, invalidated{invalidated}
    {
    }

    ~rows() override { invalidated = !observer; }
    int size() const override { return 3; }

    tracking_ptr<model>& observer;
    bool& invalidated;
};

struct self_tracked : enable_tracking_from_this<self_tracked>
{
    explicit self_tracked(tracking_ptr<self_tracked>& out)
    {
        out = tracking_from_this();
    }
};

static_assert(!std::is_copy_constructible_v<trackable<int>>);
static_assert(!std::is_move_constructible_v<trackable<int>>);
static_assert(!std::is_copy_assignable_v<trackable<int>>);
static_assert(!std::is_move_assignable_v<trackable<int>>);
static_assert(!std::is_constructible_v<tracking_ptr<int>, trackable<int>&&>);
static_assert(sizeof(trackable<self_tracked>) == sizeof(self_tracked));
} // namespace

TEST_CASE("trackable invalidates base pointers before the derived destructor")
{
    tracking_ptr<model> observer;
    bool invalidated = false;
    int seen = 0;
    {
        trackable<rows> owner{observer, invalidated};
        observer = owner;
        REQUIRE(observer.get() == owner.get());
        owner.before_destroyed().connect([&] { seen = owner->size(); });
    }
    REQUIRE(seen == 3);
    REQUIRE(invalidated);
    REQUIRE_FALSE(observer);
}

TEST_CASE("trackable shares the signal used by tracking_from_this")
{
    tracking_ptr<self_tracked> from_constructor;
    tracking_ptr<self_tracked> external;
    int calls = 0;
    {
        trackable<self_tracked> owner{from_constructor};
        external = owner;
        REQUIRE(from_constructor == external);
        REQUIRE(&owner.before_destroyed() == &external.before_destroyed());
        from_constructor.before_destroyed().connect([&] { ++calls; });
    }
    REQUIRE(calls == 1);
    REQUIRE_FALSE(from_constructor);
    REQUIRE_FALSE(external);
}

TEST_CASE("trackable supports in-place construction and const handles")
{
    struct holder
    {
        trackable<std::unique_ptr<int>> number{std::make_unique<int>(3)};
    };
    const holder object;
    tracking_ptr alias{object.number};
    **alias = 5;
    REQUIRE(**object.number == 5);
    REQUIRE(alias.get() == object.number.get());
}

TEST_CASE("a tracking pointer created during invalidation remains empty")
{
    tracking_ptr<int> late;
    {
        trackable<int> owner{42};
        owner.before_destroyed().connect([&] { late = owner; });
    }
    REQUIRE_FALSE(late);
}

TEST_CASE("bindings detach when an inline owner leaves scope")
{
    property<int> result;
    property<int> input{2};
    {
        const trackable<int> factor{3};
        result = BIND(factor, input, factor * input);
        REQUIRE(result == 6);
        *factor = 5;
        input = 4;
        REQUIRE(result == 20);
    }
    REQUIRE_FALSE(result.has_provider());
    input = 1;
    REQUIRE(result == 20);
}

TEST_CASE("trackable uses the wrapped element type for list initialization")
{
    struct names
    {
        using value_type = std::string;
        explicit names(std::vector<value_type> values) : data{std::move(values)}
        {
        }
        names(names&&) = delete;
        std::vector<value_type> data;
    };

    trackable<names> rows{{"one", "two"}};
    REQUIRE(rows->data == std::vector<std::string>{"one", "two"});
    trackable<names> empty{{}};
    REQUIRE(empty->data.empty());
    trackable<std::vector<int>> numbers{{1, 2, 3}};
    REQUIRE(*numbers == std::vector<int>{1, 2, 3});
}

namespace {
struct failed_model : enable_tracking_from_this<failed_model>
{
    failed_model(tracking_ptr<failed_model>& out, property<int>& result,
                 property<int>& input, int& notifications)
    {
        out = tracking_from_this();
        out.before_destroyed().connect([&notifications] { ++notifications; });
        result = BIND(out, input, out.factor * input);
        throw std::runtime_error{"construction failed"};
    }

    int factor = 3;
};
} // namespace

TEST_CASE(
    "failed construction invalidates escaped handles without public callbacks")
{
    tracking_ptr<failed_model> observer;
    property<int> result;
    property<int> input{2};
    int notifications = 0;
    SECTION("inline")
    {
        REQUIRE_THROWS_AS(
            (trackable<failed_model>{observer, result, input, notifications}),
            std::runtime_error);
    }
    SECTION("heap")
    {
        REQUIRE_THROWS_AS(
            make_ptr<failed_model>(observer, result, input, notifications),
            std::runtime_error);
    }
    CHECK(notifications == 0);
    CHECK_FALSE(observer);
    REQUIRE_FALSE(result.has_provider());
    input = 4;
    CHECK(result == 6);
}

TEST_CASE("unwinding destroys a completed object normally")
{
    tracking_ptr<self_tracked> observer;
    int notifications = 0;
    auto run = [&] {
        trackable<self_tracked> owner{observer};
        observer.before_destroyed().connect([&] { ++notifications; });
        throw std::runtime_error{"after construction"};
    };
    REQUIRE_THROWS_AS(run(), std::runtime_error);
    CHECK(notifications == 1);
    CHECK_FALSE(observer);
}

TEST_CASE("a tracking pointer can change owners during invalidation")
{
    trackable<int> replacement{7};
    tracking_ptr<int> observer;
    {
        trackable<int> original{3};
        original.before_destroyed().connect([&] { observer = replacement; });
        observer = original;
    }
    REQUIRE(observer.get() == replacement.get());
}

TEST_CASE("nested destruction can remove pending tracking callbacks")
{
    struct subscriber
    {
        tracking_ptr<int> watched;
    };
    std::optional<trackable<subscriber>> dependent{std::in_place};
    tracking_ptr<subscriber> external{*dependent};
    tracking_ptr<int> survivor;
    {
        trackable<int> owner{1};
        owner.before_destroyed().connect([&] { dependent.reset(); });
        dependent->get()->watched = owner;
        survivor = owner;
    }
    CHECK_FALSE(external);
    CHECK_FALSE(survivor);
}

TEST_CASE("reusing inline storage does not revive expired pointers")
{
    std::optional<trackable<int>> slot{std::in_place, 1};
    tracking_ptr<int> observer{*slot};
    slot.emplace(2);
    CHECK_FALSE(observer);
    observer = *slot;
    REQUIRE(observer);
    CHECK(*observer == 2);
}

TEST_CASE("a binding saved by a failing constructor cannot be installed later")
{
    struct failed : enable_tracking_from_this<failed>
    {
        failed(value_provider_ptr<int>& saved, property<int>& input)
        {
            auto self = tracking_from_this();
            saved = make_binding([](const failed&, int n) { return n; }, self,
                                 input);
            throw std::runtime_error{"failed"};
        }
    };
    value_provider_ptr<int> saved;
    property<int> input{2};
    SECTION("inline")
    {
        REQUIRE_THROWS_AS((trackable<failed>{saved, input}),
                          std::runtime_error);
    }
    SECTION("heap")
    {
        REQUIRE_THROWS_AS(make_ptr<failed>(saved, input), std::runtime_error);
    }
    REQUIRE(saved);
    input = 3;
    CHECK_THROWS_AS(saved->get(), std::logic_error);
    property<int> destination{7};
    CHECK_FALSE(destination.assign(std::move(saved)));
    CHECK_FALSE(destination.has_provider());
    CHECK(destination == 7);
}

TEST_CASE("a binding can wait for installation while a dependency changes")
{
    property<int> source{1};
    auto saved = make_binding([](int value) { return value + 1; }, source);
    source = 3;
    property<int> destination{std::move(saved)};
    CHECK(destination == 4);
    source = 7;
    CHECK(destination == 8);
}

TEST_CASE("all handles expire and bindings detach before public callbacks")
{
    property<int> input{2};
    property<int> direct, indirect;
    tracking_ptr<int> first, copy, late;
    int calls{};
    auto exercise = [&](auto& owner) {
        owner.before_destroyed().connect([&] {
            ++calls;
            CHECK_FALSE(first);
            CHECK_FALSE(copy);
            late = owner;
            CHECK_FALSE(late);
            CHECK_FALSE(direct.has_provider());
            CHECK_FALSE(indirect.has_provider());
            input = 5;
        });
        first = owner;
        copy = first;
        auto product = [](int a, int b) { return a * b; };
        direct = make_binding(product, owner, input);
        indirect = make_binding(product, first, input);
    };
    SECTION("inline")
    {
        trackable<int> owner{3};
        exercise(owner);
    }
    SECTION("heap")
    {
        auto owner = make_ptr<int>(3);
        exercise(owner);
    }
    CHECK(calls == 1);
    CHECK(direct == 6);
    CHECK(indirect == 6);
}

TEST_CASE("shared tracking preserves adjusted base addresses")
{
    struct left
    {
        int x = 1;
    };
    struct right
    {
        int y = 2;
    };
    struct both : left, right
    {
    };
    tracking_ptr<right> base;
    tracking_ptr<both> derived;
    {
        trackable<both> owner;
        derived = owner;
        base = derived;
        CHECK(base.get() == static_cast<right*>(owner.get()));
        CHECK(static_pointer_cast<both>(base) == derived);
        tracking_ptr<const right> moved{std::move(derived)};
        CHECK_FALSE(derived);
        CHECK(moved == base);
    }
    CHECK(base == nullptr);
    CHECK_FALSE(static_pointer_cast<both>(base));
}

TEST_CASE("expired handles retain their lifetime identity across address reuse")
{
    std::optional<trackable<int>> slot{std::in_place, 1};
    tracking_ptr first{*slot};
    auto copy = first;
    slot.emplace(2);
    tracking_ptr second{*slot};
    slot.reset();
    CHECK(first == second);
    CHECK(first.owner_equal(copy));
    CHECK_FALSE(first.owner_equal(second));
    CHECK_FALSE(first.owner_equal(tracking_ptr<int>{}));
}

TEST_CASE("A tracking property distinguishes expired identities from empty")
{
    auto a = make_ptr<int>(1);
    auto b = make_ptr<int>(2);
    tracking_ptr first{a}, second{b};
    property<tracking_ptr<int>> value{first};
    int changes = 0;
    value.value_changed().connect([&] { ++changes; });
    a.reset();
    b.reset();
    CHECK(first == second);
    CHECK_FALSE(value.assign(first));
    CHECK(value.assign(second));
    CHECK(value->owner_equal(second));
    CHECK(value.assign(tracking_ptr<int>{}));
    CHECK(value->owner_equal(tracking_ptr<int>{}));
    CHECK_FALSE(value.assign(tracking_ptr<int>{}));
    CHECK(changes == 2);
}

TEST_CASE("Bindings created during lifetime notification are already invalid")
{
    bool notified = false;
    int evaluations = 0;
    property<int> result{7};
    auto observe = [&](auto& owner) {
        owner.before_destroyed().connect([&] {
            auto late = make_binding(
                [&](int n) {
                    ++evaluations;
                    return n;
                },
                owner);
            late->set_before_invalid_callback([&] { notified = true; });
            CHECK(notified);
            if (notified)
            {
                CHECK_THROWS_AS(late->get(), std::logic_error);
                CHECK_FALSE(result.assign(std::move(late)));
            }
        });
    };
    SECTION("inline")
    {
        trackable<int> owner{3};
        observe(owner);
    }
    SECTION("heap")
    {
        auto owner = make_ptr<int>(3);
        observe(owner);
    }
    CHECK(notified);
    CHECK_FALSE(result.has_provider());
    CHECK(result == 7);
    CHECK(evaluations == 0);
}

TEST_CASE("Invalidation prevents reentrant evaluation of later bindings")
{
    auto owner = make_ptr<int>(3);
    property<int> input{2};
    int evaluations = 0;
    bool invalid = false;
    auto first = make_binding([](int v) { return v; }, owner);
    property<int> result = make_binding(
        [&](int n, int scale) {
            ++evaluations;
            return n * scale;
        },
        owner, input);
    auto saved = make_binding([](int v) { return v; }, owner);
    first->set_before_invalid_callback([&] {
        saved->set_before_invalid_callback([&] { invalid = true; });
        CHECK(invalid);
        if (invalid)
        {
            CHECK_THROWS_AS(saved->get(), std::logic_error);
            input = 4;
        }
    });
    owner.reset();
    CHECK(input == 4);
    CHECK(result == 6);
    CHECK_FALSE(result.has_provider());
    CHECK(evaluations == 1);
}

TEST_CASE("Empty pointer dependencies cannot install a provider")
{
    property<int> result{7};
    property<int> input{2};
    auto check = [&](auto& dependency) {
        auto saved =
            make_binding([](int a, int b) { return a + b; }, dependency, input);
        CHECK_THROWS_AS(saved->get(), std::logic_error);
        CHECK_FALSE(result.assign(std::move(saved)));
        CHECK_FALSE(result.has_provider());
        CHECK(result == 7);
    };
    ptr<int> empty;
    check(empty);
    tracking_ptr<int> expired;
    check(expired);
    {
        trackable<int> owner{9};
        expired = owner;
    }
    check(std::as_const(expired));
    input = 5;
    CHECK(result == 7);
}

namespace {
template <typename Handle>
concept observable_lifetime = requires(Handle& handle) {
    { handle.before_destroyed() } noexcept -> std::same_as<const signal<>&>;
    handle.before_destroyed().connect([] {});
    handle.before_destroyed() += [] {};
    handle.before_destroyed().pending_emission();
} && !requires(Handle& handle) {
    handle.before_destroyed().emit();
} && !requires(Handle& handle) { handle.before_destroyed()(); };

static_assert(observable_lifetime<ptr<int>>);
static_assert(observable_lifetime<const ptr<int>>);
static_assert(observable_lifetime<tracking_ptr<int>>);
static_assert(observable_lifetime<const tracking_ptr<int>>);
static_assert(observable_lifetime<trackable<int>>);
static_assert(observable_lifetime<const trackable<int>>);
} // namespace
