use @pony_exitcode[None](code: I32)
use b = "./builtin"
use std = "builtin"

// The module in the directory builtin doesn't replace the builtin module of the
// standard library. A relative path finds it.
actor Main
  new create(env: Env) =>
    let x: (std.U8 | None) = b.Helper(41)
    match x
    | let n: U8 => @pony_exitcode(n.i32())
    end
