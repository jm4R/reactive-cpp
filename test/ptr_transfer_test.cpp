#include <circle/reactive/ptr.hpp>

#include <catch2/catch_all.hpp>

#include <functional>

namespace {

struct base
{
    int value{};
};
struct derived : base
{
};

struct on_destroy
{
    std::function<void()> callback;
    ~on_destroy()
    {
        if (callback)
            callback();
    }
};

} // namespace

TEST_CASE("Converting move assignment notifies both lifetimes exactly once")
{
    int calls = 0;
    auto owner = circle::make_ptr<base>();
    owner->value = 7;
    auto source = circle::make_ptr<derived>();
    source->value = 9;
    circle::tracking_ptr previous = owner;
    circle::tracking_ptr next = source;
    owner.before_destroyed() += [&] {
        CHECK_FALSE(previous);
        CHECK_FALSE(source);
        CHECK(next);
        CHECK(owner->value == 7);
        owner = nullptr;
        owner.reset();
        CHECK(owner->value == 7);
        ++calls;
    };
    source.before_destroyed() += [&] {
        CHECK_FALSE(next);
        CHECK(owner->value == 9);
        ++calls;
    };
    owner = std::move(source);
    CHECK_FALSE(source);
    CHECK(calls == 1);
    CHECK(owner.get() == next.get());
    owner = circle::ptr<derived>{};
    CHECK_FALSE(owner);
    CHECK(calls == 2);
}

TEST_CASE("A destructor can repopulate an owner during explicit reset")
{
    int calls = 0;
    auto owner = circle::make_ptr<on_destroy>();
    owner->callback = [&] {
        CHECK_FALSE(owner);
        owner = circle::make_ptr<on_destroy>();
        owner.before_destroyed() += [&] { ++calls; };
    };
    owner.reset();
    REQUIRE(owner);
    CHECK(calls == 0);
    owner.reset();
    CHECK(calls == 1);
}

TEST_CASE("A destructor can replace the incoming object during move assignment")
{
    int calls = 0;
    auto owner = circle::make_ptr<on_destroy>();
    auto incoming = circle::make_ptr<on_destroy>();
    circle::tracking_ptr observed = incoming;
    incoming.before_destroyed() += [&] { ++calls; };
    owner->callback = [&] {
        CHECK(owner.get() == observed.get());
        owner = circle::make_ptr<on_destroy>();
        owner.before_destroyed() += [&] { ++calls; };
    };
    owner = std::move(incoming);
    CHECK_FALSE(incoming);
    CHECK_FALSE(observed);
    CHECK(calls == 1);
    REQUIRE(owner);
    owner.reset();
    CHECK(calls == 2);
}

TEST_CASE("Move assignment can advance a list head to its own next node")
{
    struct node
    {
        circle::ptr<node> next;
    };

    int head_calls = 0;
    int next_calls = 0;
    auto head = circle::make_ptr<node>();
    head->next = circle::make_ptr<node>();
    circle::tracking_ptr first = head;
    circle::tracking_ptr second = head->next;
    head.before_destroyed() += [&] {
        ++head_calls;
        CHECK_FALSE(first);
        CHECK_FALSE(head->next);
        CHECK(second);
    };
    head->next.before_destroyed() += [&] { ++next_calls; };

    head = std::move(head->next);

    CHECK(head_calls == 1);
    CHECK(next_calls == 0);
    REQUIRE(second);
    CHECK(head.get() == second.get());
    head.reset();
    CHECK_FALSE(second);
    CHECK(next_calls == 1);
}
