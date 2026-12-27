use "lib_col"
use c = "mine"
use col = "collections"

class B03C is B03T
  new create() => None

primitive B03Run
  fun apply(env: Env) =>
    let n = B03C.n()
    let which = if n == col.HashEq[U8].hash(3) then "collections" else n.string() end
    _P(env,
      "name-binding-inherited-default-generic-type-through-lib-alias",
      which + " " + c.HashEq[U8].hash(5).string())
