// A default method of lib's Sorter gives C the address of a method of `this`. Up
// gets that method from Sorter, and Down has its own. Expects the letters in
// order from Up, and in the opposite order from Down.
use l = "lib"

class Up is l.Sorter

class Down is l.Sorter
  fun @compare(a: Pointer[U8] tag, b: Pointer[U8] tag): I32 =>
    -(Up.compare(a, b))

actor Main
  new create(env: Env) =>
    let up: String ref = "bca".clone()
    Up.sort(up)
    env.out.print(up.clone())
    let down: String ref = "bca".clone()
    Down.sort(down)
    env.out.print(down.clone())
