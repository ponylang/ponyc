interface HasStr
  fun box take(f: {(this->String ref)} val)

class C is HasStr
  fun box take(f: {(this->String ref)} val) => None

class W
  let _c1: C ref = C
  let _c2: C ref = C

  fun box f[A: HasStr #read](b: Bool, x: A) =>
    let _ = (if b then _c1 else x end).take({(s) => None})
    let _ = (if b then _c2 else x end).>take({(s) => None})

actor Main
  new create(env: Env) => None
