// The optimizer removes the allocation in Inlined, but it's still there when
// LTO imports the method into another package. LTO must not inline it there,
// even though it's marked \inline\.
class Temporary
  let n: U64

  new create(n': U64) =>
    n = n'

primitive Inlined
  fun \noalloc, inline\ apply(n: U64): U64 =>
    Temporary(n).n

primitive CallsInlined
  fun apply(n: U64): U64 =>
    Inlined(n) + 1
