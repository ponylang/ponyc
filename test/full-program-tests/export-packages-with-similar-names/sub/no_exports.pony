// `three/util` has the same name as `one/util`, but it has no `\c_api\` types,
// so it has no header.
use "../three/util"

primitive NoExports
  fun go(x: I64): I64 => Calc.go(x)
