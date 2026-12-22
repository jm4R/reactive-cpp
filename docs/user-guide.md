# reactive-cpp user guide

Start with the [CMake setup](../README.md#installation). The examples use
C++20 and the `circle` namespace. Each example is independent. To run one,
place its code inside `main()` with the headers below.

```cpp
#include <circle/reactive/bind.hpp>
#include <circle/reactive/connections_handler.hpp>
#include <circle/reactive/observer.hpp>
#include <circle/reactive/property.hpp>
#include <circle/reactive/ptr.hpp>
#include <circle/reactive/signal.hpp>
#include <circle/reactive/transaction.hpp>

#include <cassert>
#include <iostream>
#include <memory>
#include <optional>
#include <string>
#include <utility>
```

| Task | Section |
| --- | --- |
| Store a value and observe changes | [Properties](#properties) |
| Expose state that only the owner can change | [Read-only properties and views](#read-only-properties-and-views) |
| Derive a value from other properties | [Bindings](#bindings) |
| Pass extra configuration to a calculation | [Advanced bindings](#advanced-bindings) |
| Override a value or stop following a source | [Managing bindings](#managing-bindings) |
| Validate, delay or animate a write | [Intercepting writes](#intercepting-writes) |
| Publish an event | [Signals](#signals) |
| Control a subscription's lifetime | [Connections](#connections) |
| Mute notifications temporarily | [Blocking notifications](#blocking-notifications) |
| React to several inputs in one callback | [Observers](#observers) |
| Track an object's lifetime | [Pointer tracking](#pointer-tracking) |
| Publish several changes together | [Transactions](#transactions) |
| Avoid dangling references and cycles | [Lifetime and safety](#lifetime-and-safety) |

## Properties

A `property<T>` owns a value. Read it with `get()` or `*property`, access
members with `->`, and assign a new value to notify subscribers.
Use `connect()` to initialize a consumer from the current value and keep it
up to date. Use `value_changed().connect()` to receive only future changes.

```cpp
using namespace circle;

property<std::string> title{"Draft"};
title.connect([](const auto& text) { std::cout << *text << '\n'; });
title = "Draft"; // Equal values do not trigger another notification.
title = "Ready";
assert(title == std::string{"Ready"});
assert(title->size() == 5);
```

This prints `Draft` and then `Ready`. `title |= callback` is a shorthand for
`connect()` that returns no connection, so the callback stays connected for
the lifetime of the property. Copying a property copies its current
value. Use [a binding](#bindings) to keep two values in sync.

## Read-only properties and views

Use `readonly_property<T, Owner>` to store a value in a single public member.
Only `Owner` can call `set()` with a value or a binding. Derived classes
do not inherit that access. Anyone can read, observe or bind to the property.

```cpp
using namespace circle;

struct model
{
    readonly_property<int, model> count{0};
    void append() { count.set(*count + 1); }
};

model rows;
property<int> doubled = BIND((rows.count, n), n * 2);
property_view<int> count = rows.count;
count.connect([](const auto& value) { std::cout << *value << '\n'; });
rows.append(); // Prints 1 after the initial 0.
assert(*doubled == 2);
```

Pass `property_view<T>` by value to accept properties from different owners.
A read-only property converts to a view implicitly. For a writable property,
construct the view explicitly, e.g. `property_view<int>{doubled}`.
A view borrows its source, so keep the source alive at the same address
while reading through the view. Bindings and subscriptions can outlive the view.

`connect()` and `value_changed()` behave as for [properties](#properties),
but both callbacks receive a read-only view.

## Bindings

List each input before the calculation in `BIND`. Inside the expression,
each name refers to the current value of its input. Use `(expression, name)`
to give a member a local name. Use `BIND_EQ` to follow a single source.

```cpp
using namespace circle;

struct product
{
    property<int> price{5};
} item;

property<int> quantity{2};
property total = BIND((item.price, price), quantity, price * quantity);
property display = BIND_EQ(total);
assert(*display == 10);
quantity = 3;
assert(*display == 15);
item.price = 7;
assert(*display == 21);
```

The binding computes its initial value when installed. Updates propagate
synchronously. `BIND` generates a captureless lambda, so it cannot use a
local variable. Make the value a property and list it as a dependency, or
capture it with [`make_binding`](#advanced-bindings).

## Advanced bindings

Use `make_binding` when the calculation needs extra state. It stores the
callable by value and accepts move-only lambdas, including those that own
a `std::unique_ptr`. Pass `std::move(fn)` for a named move-only callable.

```cpp
using namespace circle;

property<int> width{10};
int offset = 2;
property<int> total = make_binding(
    [offset](int w) { return w + offset; }, width);

offset = 5;
assert(*total == 12);
width = 20;
assert(*total == 22); // Uses the captured copy of 2.
```

**Captured state is not tracked.** Only the dependencies listed after the
callable trigger updates. A reference capture reads the current value on the
next evaluation, which can leave the result stale in the meantime.

```cpp
using namespace circle;

int scale = 2;
property<int> input{1};
property<int> scaled = make_binding([&scale](int v) { return v * scale; }, input);
scale = 10;
assert(*scaled == 2);
input = 3;
assert(*scaled == 30);
```

Prefer capturing fixed configuration by value. For a live scale factor, use
a `property<int>` and write `BIND(input, scale, input * scale)`. A binding can
outlive the scope that created it. With `[&]`, `[this]` or a captured raw pointer,
keep every referenced object alive while the binding can run.

The callable must accept the dependency values when invoked through a const
reference. A `mutable` lambda with a captured counter fails this check.
Keep calculations free of side effects and independent of the number of
evaluations. A const call can still modify objects through references.

## Managing bindings

`has_provider()` reports whether a property has a value provider, including
a binding.

```cpp
using namespace circle;

property<int> source{5};
property<int> result = BIND_EQ(source);
result.set_current_value(7); // result holds 7 and still follows source
source = 8;                  // result now holds 8
result = 8;                  // even an equal assignment removes the binding
assert(!result.has_provider());

result = BIND_EQ(source);
result.detach();             // keep 8 and stop following source
source = 9;
assert(*result == 8);
```

## Intercepting writes

`intercept()` installs a callback that sees every write before it is stored:
assignments, `assign()`, `set_current_value()` and binding updates. Call
`defer()` on the request to keep the current value and skip notifications.
The returned handle can later store a value directly with `publish()`, which
bypasses the interceptor. This is how an animation can take over a property.

```cpp
using namespace circle;

property<int> width{0};
std::optional<int> target;
interceptor_handle<int> animation = width.intercept(
    [&target](change_request<int>& request) {
        target = request.value();
        request.defer();
    });

width = 100; // deferred: width keeps 0 and emits nothing
assert(*width == 0 && *target == 100);

animation.publish(50); // an animation step bypasses the interceptor
assert(*width == 50);

animation.reset(); // writes are stored directly again
width = 100;
assert(*width == 100);
```

A property accepts one active interceptor. Calling `intercept()` again
before `reset()` throws `std::logic_error`. The handle does not own the
interceptor: destroying it leaves the interceptor installed, so call
`reset()` when you are done. The interceptor follows the property when it
moves and is removed when the property is destroyed.

Pass a second callback to `intercept()` to react when the interceptor is
reset or the property is destroyed, for example to stop a timer. Afterwards
`valid()` returns `false`, `publish()` returns `false` and `current()` returns
`std::nullopt`.

`request.value()` refers to the written value only during the callback, so
copy it if you need it later. A deferred write still has its other effects:
an assignment removes the binding, and `assign()` returns `false` because
the value did not change.

## Signals

Use a `signal` for an event such as a button click. Every call to `emit()`
invokes the connected callbacks synchronously, even when two events have the
same arguments. A new subscriber receives only future events.
`scored += callback` is a shorthand for `scored.connect(callback)`.

```cpp
using namespace circle;

int score = 0;
signal<int> scored;
scored.connect([&score](int points) { score += points; });
scored.emit(5);
scored.emit(5);
assert(score == 10);
```

## Connections

A plain `connection` lets you call `disconnect()` explicitly. Discarding the
handle leaves the callback connected. Use a `scoped_connection` to disconnect
automatically when the handle goes out of scope.

```cpp
using namespace circle;

int calls = 0;
signal<> clicked;
{
    scoped_connection subscription = clicked.connect([&calls] { ++calls; });
    clicked.emit();
}
clicked.emit();
assert(calls == 1);
```

For a class with several subscriptions, inherit from `connections_handler`.
`AUTO_CONNECT` binds a member function to the current object and stores a
scoped connection in the base class.

```cpp
using namespace circle;

struct counter : connections_handler
{
    int total = 0;
    explicit counter(signal<int>& scored) { AUTO_CONNECT(scored, add); }
    void add(int points) { total += points; }
};

signal<int> scored;
{
    counter player{scored};
    scored.emit(3);
    assert(player.total == 3);
}
scored.emit(2); // The counter has disconnected.
```

Arguments after the method name are passed before the signal's arguments,
so `AUTO_CONNECT(scored, add_for, player_id)` calls `add_for(player_id, points)`.
When subscribing to a property with `AUTO_CONNECT`, initialize the state
used by the callback first. The property invokes the callback immediately.

The connections are bound to `this`, so a class derived from
`connections_handler` cannot be copied or moved. Create a new object
instead, and keep it at a stable address, for example in a `std::unique_ptr`.

## Blocking notifications

A `connection_blocker` mutes one connection and a `signal_blocker` mutes every
connection of a signal. Both restore the previous state when they go out of
scope or when you call `dismiss()`, so nested blockers are safe.

```cpp
using namespace circle;

int saves = 0;
property<std::string> document{"draft"};
property<std::size_t> length = BIND(document, document.size());
connection autosave = document.value_changed().connect([&saves] { ++saves; });

{
    connection_blocker paused{autosave};
    document = "loading";
}
document = "edited";
assert(saves == 1);

{
    signal_blocker quiet{document.value_changed()};
    document = "reset";
}
assert(saves == 1);
assert(*length == 5); // bindings still follow the value
```

Notifications emitted while blocked are dropped, not replayed later. Blocking
`value_changed()` does not stop bindings, which update on `value_changing()`.
To defer notifications and publish them once, use a
[transaction](#transactions).

## Observers

Use `observer` to run a side effect when any of several inputs changes.
Installing the callback does not invoke it. Keep the observer alive for
as long as you need the subscription.

```cpp
using namespace circle;

property<int> width{10};
property<int> height{20};
int redraws = 0;
observer size{width, height};
size.set_changed_callback([&redraws] { ++redraws; });
width = 15;
height = 30;
assert(redraws == 2);
```

Use `set_destroyed_callback()` to react when an input is destroyed.
If a callback must read a writable property that can move, capture a
`property_ref` by value, e.g. `[w = property_ref{width}]`, and read `*w`.
The reference follows moves but does not extend the property's lifetime.

## Pointer tracking

`make_ptr<T>()` creates an owning `ptr<T>`. A `tracking_ptr<T>` borrows the
object and becomes null when the owner destroys it. Both can be binding
inputs. The expression receives the object by const reference.

```cpp
using namespace circle;

struct settings { int scale = 2; };
auto owner = make_ptr<settings>();
const tracking_ptr config{owner};
property<int> input{3};
property scaled = BIND(config, input, config.scale * input);
assert(*scaled == 6);

config->scale = 4;
assert(*scaled == 6);
input = 5;
assert(*scaled == 20);

owner.reset();
assert(!config);
assert(!scaled.has_provider());
input = 6;
assert(*scaled == 20);
```

The binding detaches when the tracked object is destroyed. Changing a plain
field emits no notification. To observe the scale itself, declare it as a
property and list `(owner->scale, scale)` as a dependency.

A const handle fixes which object you point to. You can still modify the
object through `get()`, `*` or `->`. Use `tracking_ptr<const T>` or
`ptr<const T>` for read-only access to the object. A const tracking handle
still becomes null when its owner destroys the object.

A getter returning `const tracking_ptr<T>&` or `const ptr<T>&` can be used
directly in `BIND`, provided the handle is valid. The binding tracks the
object selected at setup. Reassigning the underlying handle does not
redirect an existing binding to another object.

### Inline ownership with `trackable<T>`

Use `trackable<T>` for a local variable or a data member with a stable address.
It constructs `T` in place and cannot be copied, moved or reset. The wrapper
itself needs no heap allocation. Constructing `T` and connecting observers may
still allocate.

For types that accept a list of `T::value_type`, use nested braces, for
example `trackable<std::vector<int>> numbers{{1, 2, 3}};`.

```cpp
using namespace circle;

struct settings { int scale = 2; };
tracking_ptr<settings> config;
property<int> input{3};
property<int> scaled;
{
    trackable<settings> local;
    config = local;
    scaled = BIND(local, input, local.scale * input);
    assert(*scaled == 6);
}
assert(!config);
assert(!scaled.has_provider());
```

`ptr<T>`, `trackable<T>` and `tracking_ptr<T>` expose the same lifetime
signal through `const signal<>& before_destroyed() const noexcept`. Call
this accessor only on a live handle. Subscribe with `connect()` or `+=`
and keep the returned connection if you need to disconnect your own slot.
The const reference prevents callers from emitting the signal manually.

```cpp
auto owner = make_ptr<int>(42);
bool notified = false;
auto connection = owner.before_destroyed().connect([&] { notified = true; });
owner.reset();
assert(notified);
```

Do not call `disconnect_all()` or use `signal_blocker` on this signal.
Both operations compile through a const reference. Disconnecting all slots
can prevent binding cleanup, and blocking the signal can suppress other
observers' lifetime notifications.

The wrapper emits `before_destroyed()` while the complete object is still
alive. Before the first public callback, all tracking pointers are empty
and bindings that depend on the object have detached. A callback can read
the object through its owner. Creating another tracking pointer from that
owner during notification returns an empty handle.

During notification, repeated `reset()` and assignment of `nullptr` to
the same `ptr` have no effect. Moving from it, replacing its value or
destroying the handle itself calls `std::terminate()` in every build.
This includes indirect moves such as vector reallocation. Defer those
operations until the notification returns.

An explicit `reset()` empties the owner before the object's destructor
runs. Move assignment takes the incoming value out of the source before
notifying the old destination, then installs it before destroying the old
object. A destructor can therefore assign to a surviving owner without
losing that assignment. Leaving a new value in a handle that is itself
being destroyed calls `std::terminate()`.

The first tracking pointer allocates a shared state for the lifetime.
Copies share that state without subscribing to the signal or extending
the object's lifetime. Each handle keeps its own adjusted subobject address.
Use `a.owner_equal(b)` to compare lifetimes even after expiration. Ordinary
equality still compares addresses, so all expired handles compare equal to
null. Two default-constructed handles share the empty identity.

A `property<tracking_ptr<T>>` compares both the address and the lifetime
on assignment. Expiration alone emits no property notification. Explicitly
clearing an expired handle publishes one change, so dependent bindings can
observe the loss of the object. Clearing it again does nothing.

If `T` inherits from `enable_tracking_from_this`, the wrapper reuses its
signal. Inheriting from that base alone does not provide early notification.
Use `make_ptr<T>()` or `trackable<T>` and avoid creating new observers from
inside destructors.

If construction throws after `tracking_from_this()` has escaped, both
`make_ptr` and `trackable` clear the handles and detach their bindings as
the tracking base is destroyed. Public `before_destroyed()` callbacks do
not run for an incomplete object. Avoid publishing the handle until
construction succeeds. During unwinding, derived members can already be
gone before the tracking base gets a chance to invalidate it.

If a base class releases owned objects that can call back into it, call
the protected `invalidate_tracking()` at the start of that base destructor.
This invalidates existing handles and bindings without notifying public
slots. It is a fallback for incomplete construction. During normal destruction
the owner has already delivered the lifetime notification.

Call `invalidate_tracking()` only during destruction. Calling it on a live
object permanently marks its lifetime as ended. If a `ptr<T>` owns that
object, `reset()` and assignment of `nullptr` silently leave the owner
unchanged. Moving from the owner, replacing its value or destroying the
owner calls `std::terminate()`.

A binding returned by `make_binding` can wait for installation. If a
dependency dies first, assigning the expired binding leaves the destination
without a provider and preserves its last value. Calling `get()` directly on
an expired binding throws `std::logic_error`.

Passing an empty or expired pointer directly to `make_binding` produces
an already expired binding without subscribing to any inputs. This also
applies to an owner passed during its own `before_destroyed()` callback.
During teardown, changes to other inputs cannot trigger evaluation once a
tracked dependency has expired, even while bindings are still detaching.
A property containing a nullable handle remains a valid input. Its binding
can inspect the handle and choose a fallback value.

## Transactions

A transaction defers notifications for the listed properties. Direct reads
see assignments immediately. Dependent properties keep their previous values
until you call `commit()`.

```cpp
using namespace circle;

property<int> width{2};
property<int> height{3};
property area = BIND(width, height, width * height);

transaction resize{width, height};
width = 4;
height = 5;
assert(*width == 4 && *area == 6);
resize.commit();
assert(*area == 20);
```

Call `commit()` once after all writes. Only properties whose final values
differ from their starting values publish changes. Leaving the scope without
committing releases the signal blockers but neither rolls back assignments
nor publishes the deferred changes. This can leave dependent values stale.

## Lifetime and safety

- Destroying an explicitly tracked dependency detaches the binding. The
  destination keeps its last value. Check `has_provider()` if that distinction
  matters to the caller.
- Captures in bindings and callbacks have ordinary C++ lifetimes. Prefer
  value captures for configuration and disconnect callbacks before destroying
  objects they reference. A stored `[this]` can outlive its object.
- Keep a view's source alive and at a stable address when reading through
  the view. Copy the underlying value if you need an independent snapshot.
- Keep dependencies acyclic. A handler that writes back to its own input
  can trigger another synchronous notification and recurse indefinitely.
