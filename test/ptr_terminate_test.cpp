#include <circle/reactive/ptr.hpp>

#include <cstdlib>
#include <exception>
#include <string_view>
#include <vector>

namespace {
struct repopulate
{
    circle::ptr<repopulate>* owner;
    ~repopulate()
    {
        if (owner)
            *owner = circle::make_ptr<repopulate>(nullptr);
    }
};

struct base
{
};
struct derived : base
{
};
} // namespace

// Each case runs in a separate process. Only the expected contract
// violation should reach the terminate handler.
int main(int argc, char** argv)
{
    if (argc != 2)
        return EXIT_FAILURE;
    const std::string_view scenario = argv[1];
    if (scenario == "repopulate")
    {
        std::set_terminate([] { std::_Exit(EXIT_SUCCESS); });
        circle::ptr<repopulate> owner;
        owner = circle::make_ptr<repopulate>(&owner);
        return EXIT_FAILURE;
    }
    std::vector<circle::ptr<derived>> owners;
    owners.reserve(3);
    for (int i = 0; i < 3; ++i)
        owners.push_back(circle::make_ptr<derived>());
    auto other = circle::make_ptr<derived>();
    auto target = circle::make_ptr<base>();
    // A rejected move must leave the destination untouched.
    other.before_destroyed() += [] { std::_Exit(EXIT_FAILURE); };
    target.before_destroyed() += [] { std::_Exit(EXIT_FAILURE); };
    owners.front().before_destroyed() += [&] {
        std::set_terminate([] { std::_Exit(EXIT_SUCCESS); });
        if (scenario == "relocate")
            owners.reserve(owners.capacity() + 1);
        else if (scenario == "destroy")
            owners.clear();
        else if (scenario == "erase")
            owners.erase(owners.begin());
        else if (scenario == "replace")
            owners.front() = std::move(other);
        else if (scenario == "move-out")
            other = std::move(owners.front());
        else if (scenario == "convert")
            target = std::move(owners.front());
        else if (scenario == "convert-construct")
        {
            circle::ptr<base> moved = std::move(owners.front());
        }
        std::_Exit(EXIT_FAILURE);
    };
    owners.front().reset();
    return EXIT_FAILURE;
}
