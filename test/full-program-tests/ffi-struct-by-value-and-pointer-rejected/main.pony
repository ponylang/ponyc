use "handles"
use @file_of[I64](h: Handle)

// One package passes a struct by value to a C function. The other one passes a
// pointer. For a struct this small, only the declarations show the difference.
actor Main
  new create(env: Env) =>
    let h: Handle = Handle
    env.out.print((FileOf(h) + @file_of(h)).string())
