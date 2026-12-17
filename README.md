# reactive-cpp

**A powerful yet lightweight C++ library for reactive properties, bindings, and signals.**

A minimal alternative to [RxCpp](https://reactivex.io/RxCpp/) and [LiveCells](https://gutev.dev/live_cells_cpp/) — ideal for MVVM, game logic, tools, and UI frameworks.

Branch          | CI | Coverage |
:-------------: | -------- | ------- |
[`master`](https://github.com/jm4R/reactive-cpp/tree/master) | [![CI](https://github.com/jm4R/reactive-cpp/actions/workflows/ci.yml/badge.svg?branch=master)](https://github.com/jm4R/reactive-cpp/actions/workflows/ci.yml?query=branch%3Amaster) | [![coverage](https://img.shields.io/endpoint?url=https://jm4r.github.io/reactive-cpp/coverage/master/badge.json)](https://jm4r.github.io/reactive-cpp/coverage/master/) |
[`develop`](https://github.com/jm4R/reactive-cpp/tree/develop) | [![CI](https://github.com/jm4R/reactive-cpp/actions/workflows/ci.yml/badge.svg?branch=develop)](https://github.com/jm4R/reactive-cpp/actions/workflows/ci.yml?query=branch%3Adevelop) | [![coverage](https://img.shields.io/endpoint?url=https://jm4r.github.io/reactive-cpp/coverage/develop/badge.json)](https://jm4r.github.io/reactive-cpp/coverage/develop/) |

## Overview

`reactive-cpp` brings Qt/QML-style properties, bindings and signals to C++20.
Use it to keep a view model, editor or game state in sync as values change.

### Key features

- ⚡ **Synchronous propagation** with [glitch-free](https://en.wikipedia.org/wiki/Reactive_programming#Glitches) updates
- 🧩 **Declarative bindings** with explicit dependencies
- 🛡️ **Lifetime-safe bindings** that detach automatically when a dependency is destroyed
- 🔒 **Read-only properties** that only the owning class can update
- 🔔 **Signals and scoped connections** for automatic disconnection
- 📦 **Transactions** to publish several property changes together
- 🛠️ **Header-only C++20** using only the standard library

## Core Concepts

### Property

```cpp
#include <circle/reactive/property.hpp>
#include <iostream>
#include <string>

int main()
{
    circle::property<std::string> text;
    text.value_changed().connect([](const std::string& value) {
        std::cout << "The text is " << value << '\n';
    });

    text = "foo";
    text = "foo"; // Unchanged, so the callback doesn't run again.
    text = "bar";
}
```

The example prints:

```text
The text is foo
The text is bar
```

### Binding

```cpp
#include <circle/reactive/bind.hpp>
#include <algorithm>
#include <iostream>

int main()
{
    circle::property<int> a = 60;
    circle::property<int> b = 75;
    circle::property maximum = BIND(a, b, std::max(a, b));

    std::cout << *maximum << '\n'; // 75
    a = 120;
    std::cout << *maximum << '\n'; // 120
}
```

### Signal

```cpp
#include <circle/reactive/signal.hpp>
#include <iostream>

int main()
{
    circle::signal<int> scored;
    scored.connect([](int points) { std::cout << "+" << points << '\n'; });
    scored.emit(10); // +10
}
```

## Installation

Add the library as a CMake subdirectory and link the interface target.

```cmake
add_subdirectory(reactive-cpp)
target_link_libraries(myapp PRIVATE circle::reactive)
```

You can also add `reactive-cpp` via CMake/FetchContent or [CPM.cmake](https://github.com/cpm-cmake/CPM.cmake):

```cmake
CPMAddPackage("gh:jm4R/reactive-cpp#master")
target_link_libraries(myapp PRIVATE circle::reactive)
```

## Documentation

See the [user guide](docs/user-guide.md) for practical examples, from
[declaring bindings](docs/user-guide.md#bindings) to
[managing lifetimes](docs/user-guide.md#lifetime-and-safety).

## CI build targets

* GCC 10
* Clang 14 with libc++
* MSVC 2022
* Emscripten 4.0

## Comparison With Similar Libraries

### KDBindings

KDBindings and `reactive-cpp` both provide properties and signals for C++
applications. A design goal of `reactive-cpp` is glitch-free propagation.
For example, if two values depend on the same input, a binding that combines
them should see both updated values together.

### LiveCells

LiveCells supports both explicit dependencies and automatic dependency
discovery. Automatic discovery keeps expressions compact, but adds runtime
overhead because the library tracks cell reads during evaluation.

In `reactive-cpp`, bindings require an explicit list of dependencies.
This makes the dependency graph visible in the code and avoids the runtime
cost of discovering dependencies. Because every dependency is known, a binding
detaches automatically when one of them is destroyed instead of reading a
dangling object.

### RxCpp

RxCpp models streams of events with operators for filtering, combining and
transforming them over time. `reactive-cpp` models the current values of
properties and the relationships between them.

## Is this library production-ready?

Although the library is still young, it is already proving itself in some proprietary commercial products.
Feel free to report any bugs, suggestions & feedback.
