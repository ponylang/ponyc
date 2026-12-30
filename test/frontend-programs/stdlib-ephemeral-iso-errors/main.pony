// Collections and itertools APIs reject `iso`/`trn` elements where the element
// must be aliasable, `Iter.maybe` for elements that aren't `val` or `tag`, and
// filter predicates whose parameter takes `iso` instead of the aliased element.
use "collections"
use "itertools"

class C
  var n: U64 = 0

class Source is Iterator[C iso^]
  fun has_next(): Bool => true
  fun ref next(): C iso^ => recover C end

actor Counter
  be count(c: C iso) => c.n = c.n + 1

primitive P
  fun _kept_value_rejects_iso(array: Array[C iso], iter: Iter[C iso]) =>
    List[C iso].from(array)
    Iter[C iso].repeat_value(recover iso C end)
    Iter[C trn].repeat_value(recover trn C end)
    iter.intersperse[C iso](recover iso C end)
    Iter[C iso^].maybe(recover iso C end)

  fun _iter_filter_of_ephemeral_rejects_read() =>
    let counter = Counter
    let kept =
      Iter[C iso^](Source)
        .filter({(c: C iso): Bool => counter.count(consume c); true })

  fun _maybe_rejects_mutable() =>
    Iter[Stringable ref].maybe(None)

actor Main
  new create(env: Env) => None
