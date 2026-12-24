// C returns a union of tuples that Pony stores in place. The box can be one
// that C got as an Any box, with a tuple that stores its elements in another
// way than the union does. Pony has to convert that. A call with a
// `\by_value\` declaration goes through a C function that ponyc makes.

use @same[InPlace](x: Any box)
use @same_by_value[InPlace](s: Shift \by_value\, x: Any box)

type InPlace is (((U64 | None), C ref) | (U64, C val))

struct Shift
  var by: U64 = 0
  new create() => None

class C
  let n: U64
  new create(n': U64) => n = n'

primitive Show
  fun apply(t: InPlace): String =>
    match t
    | (let a: U64, let c: C box) => a.string() + " " + c.n.string()
    | (None, let c: C box) => "None " + c.n.string()
    end

actor Main
  new create(env: Env) =>
    let number: (U64, C val) = (3, recover val C(4) end)
    let none: (None, C ref) = (None, C(5))
    env.out.print(Show(@same(box_of(number))))
    env.out.print(Show(@same(box_of(none))))
    env.out.print(Show(@same_by_value(Shift, box_of(number))))
    env.out.print(Show(@same_by_value(Shift, box_of(none))))

  fun box_of(x: Any box): Any box => x
