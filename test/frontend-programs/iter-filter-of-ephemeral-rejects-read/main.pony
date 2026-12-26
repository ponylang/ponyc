// The iterator still has the element after `filter` shows it to the function. A
// function that takes it as an iso could send it to another actor, and both
// could write to it. So the function can use it only as a tag.
use "itertools"

class C
  var n: U64 = 0

class Source is Iterator[C iso^]
  fun has_next(): Bool => true
  fun ref next(): C iso^ => recover C end

actor Counter
  be count(c: C iso) => c.n = c.n + 1

actor Main
  new create(env: Env) =>
    let counter = Counter
    let kept =
      Iter[C iso^](Source)
        .filter({(c: C iso): Bool => counter.count(consume c); true })
