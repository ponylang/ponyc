// The type name in a source location has a number from a counter for the
// package. `__loc`, a bare lambda and an object literal each take one number,
// and `this~id()` takes three.
actor Main
  new create(env: Env) =>
    let line = __loc.line()
    let bare = @{(): USize => 1}
    let part = this~id()
    let o = object fun name(): String => __loc.type_name() end
    env.out.print(o.name())

  fun tag id(): USize => 2
