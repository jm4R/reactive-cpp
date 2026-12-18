# Release notes

## Unreleased

- Added experimental `trackable<T>` for local variables and data members.
  It stores the object inline at a stable address. Like `make_ptr<T>()`, it
  notifies observers before the most-derived destructor starts.
- If construction fails, the tracking base clears outstanding handles and
  disconnects dependent bindings without calling public `before_destroyed`
  handlers on a partially constructed object. Avoid publishing handles from
  constructors when possible. Derived members can unwind before the base.
- Removing intermediate callbacks reduced the size of
  `binding<int, property<int>>` from 312 to 256 bytes in a Linux x86-64 build
  with GCC 13 and libstdc++. Object sizes depend on the target and toolchain.

See the [ownership guide](docs/user-guide.md#inline-ownership-with-trackablet-experimental).
