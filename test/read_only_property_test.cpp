#include <catch2/catch_test_macros.hpp>
#include <circle/reactive/read_only_property.hpp>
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
