// An element of an iso array literal is an `as` that can't succeed, and later
// code has another error. ponyc reports the `as` error and stops, so it
// doesn't report the later error.
actor Main
  new create(env: Env) =>
    let a: Array[Any val] iso = [U16(1) as Array[U8]]
    let y: U8 = "later"
