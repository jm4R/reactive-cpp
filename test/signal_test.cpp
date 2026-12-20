#include <circle/reactive/signal.hpp>

#include <catch2/catch_all.hpp>

#include <optional>
#include <memory>
#include <string>
#include <vector>

using namespace circle;

static int global_int;

struct base
{
    virtual ~base() = default;
};

struct derived : public base
{
};

template <typename S, typename... Args>
constexpr bool can_emit = requires(S s) { s.emit(Args{}...); };

TEST_CASE("signal")
{
    STATIC_REQUIRE(
        std::is_nothrow_default_constructible_v<signal<int, std::string>>);
    STATIC_REQUIRE(
        std::is_nothrow_move_constructible_v<signal<int, std::string>>);
    STATIC_REQUIRE(std::is_nothrow_move_assignable_v<signal<int, std::string>>);
    STATIC_REQUIRE(std::is_nothrow_destructible_v<signal<int, std::string>>);

    SECTION("empty")
    {
        signal<int> s;
        s.emit(5);
    }

    SECTION("lambda")
    {
        int res{};

        signal<int> s;
        s.connect([&](int v) { res = v; });
        REQUIRE(res == 0);
        s.emit(5);
        REQUIRE(res == 5);
    }

    SECTION("function pointer")
    {
        global_int = 0;

        signal<int> s;
        s.connect(+[](int v) { global_int = v; });
        REQUIRE(global_int == 0);
        s.emit(5);
        REQUIRE(global_int == 5);
    }

    SECTION("member function")
    {
        struct lstr
        {
            void foo(int v) { res = v; }
            int res{};
        } obj;

        signal<int> s;
        s.connect(&lstr::foo, &obj);
        REQUIRE(obj.res == 0);
        s.emit(5);
        REQUIRE(obj.res == 5);
    }

    SECTION("const member function")
    {
        struct lstr
        {
            void foo(int v) const { res = v; }
            mutable int res{};
        } obj;

        signal<int> s;
        s.connect(&lstr::foo, &obj);
        REQUIRE(obj.res == 0);
        s.emit(5);
        STATIC_REQUIRE(can_emit<signal<int>, int>);
        STATIC_REQUIRE_FALSE(can_emit<const signal<int>, int>);
        REQUIRE(obj.res == 5);
    }

    SECTION("connect to const signal")
    {
        int res{};

        signal<int> s;
        std::as_const(s).connect([&](int v) { res = v; });
        REQUIRE(res == 0);
        s.emit(5);
        REQUIRE(res == 5);
    }

    SECTION("makes deep copy of functor")
    {
        struct lstr
        {
            lstr() = default;
            lstr(const lstr&) { res = 10; }
            void operator()(int v)
            {
                res = v;
                global_int = v;
            }
            int res{};
        } obj;

        global_int = 0;

        signal<int> s;
        s.connect(obj);
        REQUIRE(obj.res == 0);
        REQUIRE(global_int == 0);
        s.emit(5);
        REQUIRE(obj.res == 0);
        REQUIRE(global_int == 5);
    }

    SECTION("makes deep copy of functor with const operator")
    {
        struct lstr
        {
            lstr() = default;
            lstr(const lstr&) { res = 10; }
            void operator()(int v) const
            {
                res = v;
                global_int = v;
            }
            mutable int res{};
        } obj;

        global_int = 0;

        signal<int> s;
        s.connect(obj);
        REQUIRE(obj.res == 0);
        REQUIRE(global_int == 0);
        s.emit(5);
        REQUIRE(obj.res == 0);
        REQUIRE(global_int == 5);
    }

    SECTION("various value categories parameters")
    {
        int res{};

        signal<int> s;
        s.connect([&](int v) { res = v; });
        REQUIRE(res == 0);
        s.emit(5);
        REQUIRE(res == 5);
        {
            int val = 105;
            s.emit(val);
            REQUIRE(res == 105);
            val = 110;
            s.emit(std::move(val));
            REQUIRE(res == 110);
        }
        {
            const int val = 205;
            s.emit(val);
            REQUIRE(res == 205);
        }
    }

    SECTION("ignore parameter")
    {
        int res{};

        signal<int, char> s;
        s.connect([&](int v) { res = v; });
        REQUIRE(res == 0);
        s.emit(5, 'a');
        REQUIRE(res == 5);
    }

    SECTION("provide first parameters by value")
    {
        int res{};

        signal<int> s;
        int a = 1000;
        s.connect([&](int a, int b, int v) { res = a + b + v; }, a, 100);
        REQUIRE(res == 0);
        s.emit(5);
        REQUIRE(res == 1105);
        a = 0;
        s.emit(6);
        REQUIRE(res == 1106);
    }

    SECTION("provide first parameters by r-value")
    {
        int res{};

        signal<int> s;
        std::vector<int> a;
        a.assign(50, 1000);
        s.connect([&](const std::vector<int> a, int b,
                      int v) { res = a[49] + b + v; },
                  a, 100);
        a.clear();
        REQUIRE(res == 0);
        s.emit(5);
        REQUIRE(res == 1105);
        s.emit(6);
        REQUIRE(res == 1106);
    }

    SECTION("take better matched overload")
    {
        struct lstr
        {
            void operator()() { global_int = 1; }
            void operator()(int) { global_int = 2; }
            void operator()(int, int, int) { global_int = 3; }
        } obj;

        global_int = 0;
        signal<int> s;

        SECTION("exact match")
        {
            s.connect(obj);
            REQUIRE(global_int == 0);
            s.emit(5);
            REQUIRE(global_int == 2);
        }

        SECTION("additional arg but ignored")
        {
            s.connect(obj, 1);
            REQUIRE(global_int == 0);
            s.emit(5);
            REQUIRE(global_int == 2);
        }

        SECTION("additional args used")
        {
            s.connect(obj, 1, 2);
            REQUIRE(global_int == 0);
            s.emit(5);
            REQUIRE(global_int == 3);
        }
    }

    SECTION("use specified overload for member function")
    {
        struct lstr
        {
            void foo() { global_int = 1; }
            void foo(int) { global_int = 2; }
            void foo(int, int, int) { global_int = 3; }
        } obj;

        global_int = 0;

        signal<int> s;
        s.connect(static_cast<void (lstr::*)(int)>(&lstr::foo), &obj);
        REQUIRE(global_int == 0);
        s.emit(5);
        REQUIRE(global_int == 2);
    }

    SECTION("move constructor")
    {
        int res{};

        signal<int> s1;
        s1.connect([&](int v) { res = v; });
        auto s2 = std::move(s1);
        s2.emit(5);
        REQUIRE(res == 5);
        s1.emit(10);
        REQUIRE(res == 5);
    }

    SECTION("move assignment operator")
    {
        int res{};

        signal<int> s1;
        s1.connect([&](int v) { res = v; });
        signal<int> s2;
        s2 = std::move(s1);
        s2.emit(5);
        REQUIRE(res == 5);
        s2.disconnect_all();
        s2.emit(10);
        REQUIRE(res == 5);
    }

    SECTION("connect during iteration")
    {
        signal<> s;

        int external_called = 0;
        int internal_called = 0;

        auto internal = [&] { ++internal_called; };

        s.connect([&] {
            if (!external_called)
            {
                s.connect(internal);
            }
            ++external_called;
        });

        s.emit();
        REQUIRE(external_called == 1);
        REQUIRE(internal_called == 0);

        s.emit();
        REQUIRE(external_called == 2);
        REQUIRE(internal_called == 1);
    }

    SECTION("connect during iteration with vector reallocation")
    {
        signal<> s;

        int external_called = 0;
        int internal_called = 0;

        auto internal = [&] { ++internal_called; };

        s.connect([&] {
            s.connect(internal);
            ++external_called;
        });

        for (int i = 0; i < 100; ++i)
        {
            internal_called = 0;
            external_called = 0;
            s.emit();
            REQUIRE(external_called == 1);
            CHECK(internal_called == i);
        }
    }

    SECTION("pending emission visible inside handler")
    {
        signal<int> s;
        bool called = false;

        s.connect([&](int) {
            REQUIRE(s.pending_emission());
            called = true;
        });

        REQUIRE_FALSE(s.pending_emission());
        s.emit(1);
        REQUIRE(called);
        REQUIRE_FALSE(s.pending_emission());
    }

    SECTION("emitting with r-value should call all slots with a copy")
    {
        signal<std::string> s;
        std::string res1;
        std::string res2;

        s.connect([&](std::string v) { res1 = std::move(v); });
        s.connect([&](std::string v) { res2 = std::move(v); });
        s.emit(std::string{"easter"});

        REQUIRE(res1 == "easter");
        REQUIRE(res2 == "easter");
    }

    SECTION("emitting reference to polymorphic type")
    {
        signal<base&> s;
        derived obj;
        s.connect(
            [&](base& v) { REQUIRE(dynamic_cast<derived*>(&v) != nullptr); });
        s.emit(obj);
    }
}

TEST_CASE("signal_blocker")
{
    STATIC_REQUIRE(
        std::is_nothrow_constructible_v<signal_blocker, signal<int>&>);
    STATIC_REQUIRE(std::is_move_assignable_v<signal_blocker>);

    int res1{};
    int res2{};

    signal<int> s;
    connection c1 = s.connect([&](int val) { res1 = val; });
    connection c2 = s.connect([&](int val) { res2 = val; });

    s.emit(5);
    REQUIRE(res1 == 5);
    REQUIRE(res2 == 5);

    SECTION("no already blocked connections")
    {
        {
            signal_blocker blocker1{s};
            s.emit(10);
            {
                signal_blocker blocker2{s};
                s.emit(15);
            }
            s.emit(20);
            REQUIRE(c1.blocked());
            REQUIRE(c2.blocked());
        }

        REQUIRE(res1 == 5);
        REQUIRE(res2 == 5);
        REQUIRE(!c1.blocked());
        REQUIRE(!c2.blocked());

        s.emit(25);
        REQUIRE(res1 == 25);
        REQUIRE(res2 == 25);
    }

    SECTION("some connections already blocked")
    {
        c2.block(true);

        {
            signal_blocker blocker1{s};
            s.emit(10);
            {
                signal_blocker blocker2{s};
                s.emit(15);
            }
            s.emit(20);
            REQUIRE(c1.blocked());
            REQUIRE(c2.blocked());
        }

        REQUIRE(res1 == 5);
        REQUIRE(res2 == 5);
        REQUIRE(!c1.blocked());
        REQUIRE(c2.blocked());

        s.emit(25);
        REQUIRE(res1 == 25);
        REQUIRE(res2 == 5);
    }

    SECTION("move assignment keeps connections blocked")
    {
        {
            signal_blocker blocker1{s};
            signal_blocker blocker2{s};

            blocker2 = std::move(blocker1);
            s.emit(30);

            REQUIRE(res1 == 5);
            REQUIRE(res2 == 5);
            REQUIRE(c1.blocked());
            REQUIRE(c2.blocked());
        }

        REQUIRE_FALSE(c1.blocked());
        REQUIRE_FALSE(c2.blocked());
        s.emit(35);
        REQUIRE(res1 == 35);
        REQUIRE(res2 == 35);
    }
}

TEST_CASE("connection")
{
    STATIC_REQUIRE(std::is_nothrow_default_constructible_v<connection>);
    STATIC_REQUIRE(std::is_nothrow_move_constructible_v<connection>);
    STATIC_REQUIRE(std::is_nothrow_move_assignable_v<connection>);
    STATIC_REQUIRE(std::is_nothrow_copy_constructible_v<connection>);
    STATIC_REQUIRE(std::is_nothrow_copy_assignable_v<connection>);
    STATIC_REQUIRE(std::is_nothrow_destructible_v<connection>);
    SECTION("empty")
    {
        connection c;
        REQUIRE_FALSE(c.active());
    }

    SECTION("simple")
    {
        int res{};

        signal<int> s;
        connection c = s.connect([&](int v) { res = v; });
        s.emit(5);
        c.disconnect();
        s.emit(10);
        REQUIRE(res == 5);
    }

    SECTION("copy")
    {
        int res{};

        signal<int> s;
        connection c = s.connect([&](int v) { res = v; });
        s.emit(5);
        auto c2 = c;
        c2.disconnect();
        s.emit(10);
        REQUIRE(res == 5);
    }

    SECTION("move")
    {
        int res{};

        signal<int> s;
        connection c = s.connect([&](int v) { res = v; });
        s.emit(5);
        auto c2 = std::move(c);
        c2.disconnect();
        s.emit(10);
        REQUIRE(res == 5);
    }

    SECTION("belongs_to")
    {
        signal<int> s1;
        signal<float> s2;
        connection c1 = s1.connect([]() {});
        connection c2 = s2.connect([]() {});
        REQUIRE(c1.belongs_to(s1));
        REQUIRE(c2.belongs_to(s2));
        REQUIRE_FALSE(c1.belongs_to(s2));
        REQUIRE_FALSE(c2.belongs_to(s1));
    }

    SECTION("active")
    {
        signal<int> s1;
        signal<float> s2;
        connection c1 = s1.connect([]() {});
        connection c2 = s2.connect([]() {});
        REQUIRE(c1.active());
        REQUIRE(c2.active());
        c1.block(true);
        c2.disconnect();
        REQUIRE(c1.active());
        REQUIRE_FALSE(c2.active());
    }

    SECTION("blocked")
    {
        signal<int> s1;
        signal<float> s2;
        connection c1 = s1.connect([]() {});
        connection c2 = s2.connect([]() {});
        REQUIRE(c1.active());
        REQUIRE(c2.active());
        c1.block(true);
        c2.disconnect();
        REQUIRE(c1.blocked());
        // REQUIRE_FALSE(c2.blocked());
    }

    SECTION("conection to deleted signal")
    {
        connection c;
        {
            signal<> s;
            c = s.connect([] {});
            REQUIRE(c.active());
        }
        REQUIRE_FALSE(c.active());
        c.disconnect();
        REQUIRE_FALSE(c.active());
    }

    SECTION("disconnect invoked during iteration")
    {
        int res1{};
        int res2{};
        int res3{};

        signal<> s;
        connection c1 = s.connect([&] { res1++; });
        connection c2 = s.connect([&] { res2++; });
        connection c3 = s.connect([&] {
            res3++;
            c2.disconnect();
        });

        s();
        REQUIRE(res1 == 1);
        REQUIRE(res2 == 1);
        REQUIRE(res3 == 1);

        s();
        REQUIRE(res1 == 2);
        REQUIRE(res2 == 1);
        REQUIRE(res3 == 2);
    }

    SECTION("disconnectand & emit invoked during iteration")
    {
        signal<> s;
        connection c;
        int res{};

        c = s.connect([&] {
            c.disconnect();
            ++res;
            s.emit();
        });

        s.emit();
        REQUIRE(res == 1);
        REQUIRE_FALSE(c.active());
        s.emit();
        REQUIRE(res == 1);
    }

    SECTION("disconnectand_all & emit invoked during iteration")
    {
        signal<> s;
        connection c;
        int res{};

        s.connect([&] { ++res; });
        c = s.connect([&] {
            s.disconnect_all();
            ++res;
            s.emit();
        });
        s.connect([&] { ++res; });

        s.emit();
        REQUIRE(res == 2);
        REQUIRE_FALSE(c.active());
        s.emit();
        REQUIRE(res == 2);
    }

    SECTION("disconnect_all removes pending connections")
    {
        signal<> s;
        int primary_called{};
        int pending_called{};

        s.connect([&] {
            ++primary_called;
            s.connect([&] { ++pending_called; });
            s.disconnect_all();
        });

        s.emit();
        REQUIRE(primary_called == 1);

        s.emit();
        REQUIRE(primary_called == 1);
        REQUIRE(pending_called == 0);
    }

    SECTION("disconnect not-invoked during iteration")
    {
        int res1{};
        int res2{};
        int res3{};

        connection* c2ptr{};
        signal<> s;
        connection c1 = s.connect([&] {
            res1++;
            c2ptr->disconnect();
        });
        connection c2 = s.connect([&] { res2++; });
        connection c3 = s.connect([&] { res3++; });
        c2ptr = &c2;

        s();
        REQUIRE(res1 == 1);
        REQUIRE(res2 == 0);
        REQUIRE(res3 == 1);

        s();
        REQUIRE(res1 == 2);
        REQUIRE(res2 == 0);
        REQUIRE(res3 == 2);
    }

    SECTION("self-disconnect during iteration")
    {
        int res1{};
        int res2{};
        int res3{};

        connection* c2ptr{};
        signal<> s;
        connection c1 = s.connect([&] { res1++; });
        connection c2 = s.connect([&] {
            c2ptr->disconnect();
            res2++;
        });
        connection c3 = s.connect([&] { res3++; });
        c2ptr = &c2;

        s();
        REQUIRE(res1 == 1);
        REQUIRE(res2 == 1);
        REQUIRE(res3 == 1);

        s();
        REQUIRE(res1 == 2);
        REQUIRE(res2 == 1);
        REQUIRE(res3 == 2);
    }

    SECTION("connect & disconnect during iteration")
    {
        signal<> s;

        int external_called = 0;
        int internal_called = 0;

        auto internal = [&] { ++internal_called; };

        s.connect([&] {
            if (!external_called)
            {
                connection c = s.connect(internal);
                c.disconnect();
            }
            ++external_called;
        });

        s.emit();
        REQUIRE(external_called == 1);
        REQUIRE(internal_called == 0);

        s.emit();
        REQUIRE(external_called == 2);
        REQUIRE(internal_called == 0);
    }
}

TEST_CASE("scoped_connection")
{
    STATIC_REQUIRE(std::is_nothrow_default_constructible_v<scoped_connection>);
    STATIC_REQUIRE(std::is_nothrow_move_constructible_v<scoped_connection>);
    STATIC_REQUIRE(std::is_nothrow_move_assignable_v<scoped_connection>);
    STATIC_REQUIRE(std::is_nothrow_destructible_v<scoped_connection>);
    SECTION("simple")
    {
        int res{};

        signal<int> s;
        {
            scoped_connection c = s.connect([&](int v) { res = v; });
            s.emit(5);
        }
        s.emit(10);
        REQUIRE(res == 5);
    }

    SECTION("release")
    {
        int res{};

        signal<int> s;
        scoped_connection c = s.connect([&](int v) { res = v; });
        s.emit(5);
        c.release();
        s.emit(10);
        REQUIRE(res == 10);
    }

    SECTION("disconnect manually")
    {
        int res{};

        signal<int> s;
        scoped_connection c = s.connect([&](int v) { res = v; });
        s.emit(5);
        c.disconnect();
        s.emit(10);
        REQUIRE(res == 5);
    }

    SECTION("operator=(connection) disconnects old connection")
    {
        int res{};

        signal<int> s;
        scoped_connection c = s.connect([&](int v) { res += v; });
        c = s.connect([&](int v) { res += v * 100; });
        s.emit(5);
        REQUIRE(res == 500);
    }

    SECTION("operator=(scoped_connection&&) disconnects old connection")
    {
        int res{};

        signal<int> s;
        scoped_connection c = s.connect([&](int v) { res += v; });
        c = scoped_connection{};
        s.emit(5);
        REQUIRE(res == 0);
    }

    SECTION("overlive signal")
    {
        int res{};

        std::optional<signal<int>> s;
        s.emplace();
        {
            scoped_connection c = s->connect([&](int v) { res = v; });
            s.reset();
        }
        REQUIRE(res == 0);
    }
}

TEST_CASE("connection_blocker")
{
    STATIC_REQUIRE(
        std::is_nothrow_constructible_v<connection_blocker, connection>);
    STATIC_REQUIRE(std::is_nothrow_destructible_v<signal<int, std::string>>);

    int res{};

    signal<int> s;
    connection c = s.connect([&](int val) { res = val; });

    s.emit(5);

    REQUIRE(res == 5);

    {
        connection_blocker blocker1{c};
        s.emit(10);
        {
            connection_blocker blocker2{c};
            s.emit(15);
        }
        s.emit(20);
        REQUIRE(c.blocked());
    }

    REQUIRE(res == 5);
    REQUIRE(!c.blocked());

    s.emit(25);
    REQUIRE(res == 25);
}

TEST_CASE("Signal destruction during emission disconnects remaining callbacks",
          "[signal][regression]")
{
    auto s = std::make_unique<signal<>>();
    bool callback_returned = false;
    int remaining_calls = 0;
    connection first;
    connection remaining;

    first = s->connect([&] {
        s.reset();
        // Destruction must revoke connections even while emit keeps the
        // invocation storage alive until this callback returns.
        CHECK_FALSE(first.active());
        CHECK_FALSE(remaining.active());
        callback_returned = true;
    });
    remaining = s->connect([&] { ++remaining_calls; });

    s->emit();

    REQUIRE_FALSE(s);
    REQUIRE(callback_returned);
    REQUIRE(remaining_calls == 0);
    REQUIRE_FALSE(first.active());
    REQUIRE_FALSE(remaining.active());
}

TEST_CASE("bad usage")
{
    signal<int> s;
    connection c;
    REQUIRE(c.block(true));
    REQUIRE(c.blocked());

    c = s.connect([&] {
        c.disconnect();
        REQUIRE(c.block(true));
        REQUIRE(c.blocked());
    });

    s.emit(5);

    REQUIRE(c.block(true));
    REQUIRE(c.blocked());

    {
        connection_blocker blocker{c};
    }
}

TEST_CASE("Looking up and disconnecting a slot does not copy callbacks")
{
    struct callback
    {
        int& copies;
        explicit callback(int& count) : copies{count} {}
        callback(const callback& other) : copies{other.copies} { ++copies; }
        void operator()() const {}
    };

    int copies = 0;
    signal<> changed;
    auto first = changed.connect(callback{copies});
    auto second = changed.connect(callback{copies});
    copies = 0;
    REQUIRE(first.active());
    CHECK(copies == 0);
    second.disconnect();
    CHECK(copies == 0);
}
