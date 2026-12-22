# Release notes

## Unreleased

- Moving, replacing or destroying a notifying `ptr<T>` now calls
  `std::terminate()`, including during container relocation. A nested
  `reset()` or assignment of `nullptr` still has no effect.
- Fixed move assignment from `ptr<Derived>` to `ptr<Base>`. Move assignment
  now empties the source before notifying the destination and installs
  the new value before destroying the previous object. Explicit `reset()`
  clears the owner before running the object's destructor.
- Added `trackable<T>` for local variables and data members.
  It stores the object inline at a stable address. Like `make_ptr<T>()`, it
  notifies observers before the most-derived destructor starts.
- If construction fails, the tracking base clears outstanding handles and
  disconnects dependent bindings without calling public `before_destroyed`
  handlers on a partially constructed object. Avoid publishing handles from
  constructors when possible. Derived members can unwind before the base.
- Removing intermediate callbacks reduced the size of
  `binding<int, property<int>>` from 312 to 256 bytes in a Linux x86-64 build
  with GCC 13 and libstdc++. Object sizes depend on the target and toolchain.

See the [ownership guide](docs/user-guide.md#inline-ownership-with-trackablet).
