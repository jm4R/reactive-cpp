#include <catch2/catch_test_macros.hpp>
#include <circle/reactive/bind.hpp>
#include <circle/reactive/property.hpp>
#include <memory>
#include <optional>
#include <string>
#include <type_traits>
#include <vector>

using namespace circle;

namespace {
struct model
{
    read_only_property<int, model> count{2};
    void update(int n) { count.set(n); }
};

template <typename P>
concept can_set = requires(P& p) { p.set(1); };

using count_type = decltype(model::count);
static_assert(!can_set<count_type>);
static_assert(!std::is_assignable_v<count_type&, int>);
static_assert(!std::is_move_constructible_v<count_type>);
static_assert(!std::is_move_assignable_v<count_type>);
static_assert(!std::is_convertible_v<count_type&, property<int>&>);
} // namespace

TEST_CASE("read-only property observes owner updates")
{
    model m;
    std::vector<int> seen;
    m.count.connect([&](const auto& value) {
        static_assert(std::same_as<decltype(value), const property_view<int>&>);
        seen.push_back(*value);
    });
    m.update(5);
    m.update(5);
    REQUIRE(m.count == 5);
    REQUIRE(seen == std::vector<int>{2, 5});
}

TEST_CASE("bindings read owning properties and borrowed views")
{
    property<int> result;
    {
        model m;
        property_view<int> view = m.count;
        result = BIND((m.count, count), view, count + view);
        REQUIRE(*result == 4);
        m.update(3);
        REQUIRE(*result == 6);
    }
    REQUIRE(*result == 6);
}

TEST_CASE("writable properties compare with read-only fields and views in "
          "either order")
{
    model m;
    property<int> value{2};
    property_view<int> view = m.count;
    REQUIRE(m.count == value);
    REQUIRE(value == m.count);
    REQUIRE(view == value);
    REQUIRE(value == view);

    m.update(3);
    REQUIRE(m.count != value);
    REQUIRE(value != m.count);
    REQUIRE(view != value);
    REQUIRE(value != view);
}

static_assert(sizeof(property_view<int>) == sizeof(void*));
static_assert(!std::is_assignable_v<property_view<int>&, int>);
static_assert(!std::is_assignable_v<property_view<int>&, property_view<int>>);
static_assert(!std::is_convertible_v<property_view<int>, const property<int>&>);
static_assert(!std::is_constructible_v<property_view<int>, property<int>&&>);

TEST_CASE("Read-only views preserve binding publication order",
          "[property][read-only]")
{
    property<int> writer{1};
    const property_view<int> view{writer};
    property<int> doubled{BIND((view, value), value * 2)};
    std::vector<int> changes;
    view.value_changing().connect([&](const auto& observed) {
        static_assert(std::is_same_v<std::decay_t<decltype(observed)>,
                                     property_view<int>>);
        changes.push_back(*observed);
    });
    view.value_changed().connect([&](const auto& observed) {
        REQUIRE(*doubled == *observed * 2);
        changes.push_back(*doubled);
    });
    writer = 3;
    REQUIRE(changes == std::vector<int>{3, 6});
    REQUIRE(view == 3);
    REQUIRE(3 == view);
    REQUIRE(view != 4);
}

TEST_CASE("Read-only connections subscribe immediately and retain arguments",
          "[property][read-only]")
{
    property<std::string> writer{"first"};
    property_view<std::string> view{writer};
    std::vector<std::string> values;
    auto callback = [](std::vector<std::string>* output, const auto& value) {
        output->push_back(value.get());
    };
    scoped_connection observation = view.connect(callback, &values);
    writer = "second";
    REQUIRE(view->size() == 6);
    REQUIRE(values == std::vector<std::string>{"first", "second"});
    observation.disconnect();
    writer = "third";
    REQUIRE(values.size() == 2);
}

TEST_CASE("Read-only bindings follow the writer after moving storage",
          "[property][read-only]")
{
    property<int> original{2};
    const property_view<int> view{original};
    property<int> destination{BIND_EQ(view)};
    property<int> moved{std::move(original)};
    moved = 7;
    REQUIRE(destination == 7);
}

TEST_CASE(
    "Read-only bindings survive writer destruction without dangling writes",
    "[property][read-only]")
{
    property<int> destination{0};
    auto writer = std::make_unique<property<int>>(4);
    int destructions = 0;
    {
        const property_view<int> view{*writer};
        view.before_destroyed() += [&](const auto& value) {
            REQUIRE(value == 4);
            ++destructions;
        };
        destination = BIND_EQ(view);
    }
    writer.reset();
    REQUIRE(destructions == 1);
    REQUIRE(destination == 4);
    destination = 9;
    REQUIRE(destination == 9);
}

TEST_CASE("An immediate read-only callback may destroy its writer",
          "[property][read-only]")
{
    auto writer = std::make_unique<property<int>>(1);
    const property_view<int> view{*writer};
    auto observation = view.connect([&] { writer.reset(); });
    REQUIRE_FALSE(writer);
    REQUIRE_FALSE(observation.active());
}

TEST_CASE("An immediate read-only callback may move its writer",
          "[property][read-only]")
{
    property<int> writer{1};
    const property_view<int> view{writer};
    std::optional<property<int>> moved;
    std::vector<int> values;
    scoped_connection observation = view.connect([&](const auto& value) {
        values.push_back(*value);
        if (!moved)
        {
            moved.emplace(std::move(writer));
        }
    });
    *moved = 3;
    REQUIRE(values == std::vector<int>{1, 3});
}

TEST_CASE(
    "Destroying a writer during read-only notification cancels later slots",
    "[property][read-only]")
{
    auto writer = std::make_unique<property<int>>(0);
    const property_view<int> view{*writer};
    bool late_callback = false;
    view.value_changed() += [&] { writer.reset(); };
    view.value_changed() += [&] { late_callback = true; };
    *writer = 1;
    REQUIRE_FALSE(writer);
    REQUIRE_FALSE(late_callback);
}
