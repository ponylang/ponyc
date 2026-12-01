// An object literal in an iso array literal has an error in its own body, and
// later code has another error. ponyc reports the literal's error and stops,
// so it doesn't report the later error.
actor Main
  new create(env: Env) =>
    let a: Array[Any val] iso = [object val fun f(): U8 => "x" end]
    let y: U8 = "later"
