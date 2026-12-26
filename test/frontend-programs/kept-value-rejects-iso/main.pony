// These methods keep a value and give it to the program more than once, so the
// value can't be an iso or a trn. `maybe` gives its value once, but it has it
// as a parameter, which can't be an iso^.
use "collections"
use "itertools"

class C

primitive P
  fun f(array: Array[C iso], iter: Iter[C iso]) =>
    List[C iso].from(array)
    Iter[C iso].repeat_value(recover iso C end)
    Iter[C trn].repeat_value(recover trn C end)
    iter.intersperse[C iso](recover iso C end)
    Iter[C iso^].maybe(recover iso C end)

actor Main
  new create(env: Env) => None
