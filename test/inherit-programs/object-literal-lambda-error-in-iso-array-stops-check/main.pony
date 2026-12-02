// A lambda in an iso array literal has an error in its body, and later code
// has another error. ponyc reports the lambda's error and stops, so it
// doesn't report the later error.
actor Main
  new create(env: Env) =>
    let a: Array[Any val] iso = [{(): U8 => "x"} val]
    let y: U8 = "later"
