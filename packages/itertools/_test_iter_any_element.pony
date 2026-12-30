use "collections"
use "pony_test"

class \nodoc\ iso _TestIterAnyElement is UnitTest
  """
  `next` gives the elements in order and then an error if the type of the
  elements is `Any`, with and without calls of `has_next`.
  """
  fun name(): String => "itertools/Iter/any_element"

  fun apply(h: TestHelper) =>
    let make =
      {(): Iter[Any val] =>
        Iter[Any val]([as Any val: "a"; "b"; "b"; "c"].values())
      }

    for ask in [false; true].values() do
      let check = this~_check(h, ask)
      check("maybe", Iter[Any val].maybe("a"), "a")
      check("filter", make().filter({(x) => true }), "abbc")
      check(
        "filter_stateful",
        make().filter_stateful({(x) => true }),
        "abbc")
      check("filter_map", make().filter_map[Any val]({(x) => x }), "abbc")
      check(
        "filter_map_stateful",
        make().filter_map_stateful[Any val]({(x) => x }),
        "abbc")
      check("dedup", make().dedup[_TestIterAnyElementHash](), "abc")
      check("skip_while", make().skip_while({(x) => false }), "abbc")
      check("step_by", make().step_by(2), "ab")
      check("take_while", make().take_while({(x) => true }), "abbc")
      check("unique", make().unique[_TestIterAnyElementHash](), "abc")
    end

  fun _check(
    h: TestHelper,
    ask: Bool,
    case: String,
    iter: Iter[Any val],
    expected: String)
  =>
    let actual = String
    // One more than the elements, in case that `next` never raises an error.
    var calls = expected.size() + 1
    while (calls > 0) and ((not ask) or iter.has_next()) do
      calls = calls - 1
      try
        actual.append(
          match iter.next()?
          | let s: String => s
          else "?"
          end)
      else
        break
      end
    end
    h.assert_eq[String box](
      expected,
      actual,
      case + if ask then " with has_next" else "" end)

primitive \nodoc\ _TestIterAnyElementHash is HashFunction[Any val]
  """
  All elements have the same hash, and it's the one that `dedup` starts with. An
  object that isn't an element is equal to everything, so that `dedup` loses an
  element if it compares one with that.
  """
  fun hash(x: Any val): USize => 0

  fun eq(x: Any val, y: Any val): Bool =>
    match (x, y)
    | (let x': String, let y': String) => x' == y'
    else
      true
    end

class \nodoc\ iso _TestIterMutableAnyElement is UnitTest
  """
  For elements of type `Any ref`, `Any box` or `Any tag`, each iterator returns
  the expected objects and then raises an error.
  """
  fun name(): String => "itertools/Iter/mutable_any_element"

  fun apply(h: TestHelper) =>
    let a: String ref = String .> append("a")
    let b: String ref = String .> append("b")

    let refs =
      {ref(): Iter[Any ref] => Iter[Any ref]([as Any ref: a; b; b].values()) }
    _Same[Any ref](h, "ref once", Iter[Any ref].once(a), [a])
    _Same[Any ref](h, "ref filter", refs().filter({(x) => true }), [a; b; b])
    _Same[Any ref](
      h,
      "ref filter_map",
      refs().filter_map[Any ref]({(x) => x }),
      [a; b; b])
    _Same[Any ref](h, "ref dedup", refs().dedup(), [a; b])
    _Same[Any ref](
      h, "ref skip_while", refs().skip_while({(x) => false }), [a; b; b])
    _Same[Any ref](h, "ref step_by", refs().step_by(2), [a; b])
    _Same[Any ref](
      h, "ref take_while", refs().take_while({(x) => true }), [a; b; b])
    _Same[Any ref](h, "ref unique", refs().unique(), [a; b])

    let boxes =
      {ref(): Iter[Any box] => Iter[Any box]([as Any box: a; b; b].values()) }
    _Same[Any box](h, "box once", Iter[Any box].once(a), [a])
    _Same[Any box](h, "box filter", boxes().filter({(x) => true }), [a; b; b])
    _Same[Any box](
      h,
      "box filter_map",
      boxes().filter_map[Any box]({(x) => x }),
      [a; b; b])
    _Same[Any box](h, "box dedup", boxes().dedup(), [a; b])
    _Same[Any box](
      h, "box skip_while", boxes().skip_while({(x) => false }), [a; b; b])
    _Same[Any box](h, "box step_by", boxes().step_by(2), [a; b])
    _Same[Any box](
      h, "box take_while", boxes().take_while({(x) => true }), [a; b; b])
    _Same[Any box](h, "box unique", boxes().unique(), [a; b])

    let tags =
      {ref(): Iter[Any tag] => Iter[Any tag]([as Any tag: a; b; b].values()) }
    _Same[Any tag](h, "tag once", Iter[Any tag].once(a), [a])
    _Same[Any tag](h, "tag maybe", Iter[Any tag].maybe(a), [a])
    _Same[Any tag](h, "tag filter", tags().filter({(x) => true }), [a; b; b])
    _Same[Any tag](
      h,
      "tag filter_map",
      tags().filter_map[Any tag]({(x) => x }),
      [a; b; b])
    _Same[Any tag](h, "tag dedup", tags().dedup(), [a; b])
    _Same[Any tag](
      h, "tag skip_while", tags().skip_while({(x) => false }), [a; b; b])
    _Same[Any tag](h, "tag step_by", tags().step_by(2), [a; b])
    _Same[Any tag](
      h, "tag take_while", tags().take_while({(x) => true }), [a; b; b])
    _Same[Any tag](h, "tag unique", tags().unique(), [a; b])

primitive \nodoc\ _Same[A: Any #alias]
  """
  Checks that `iter` gives the objects in `expected`, and then an error.
  """
  fun apply(
    h: TestHelper,
    case: String,
    iter: Iter[A],
    expected: Array[Any tag])
  =>
    for object' in expected.values() do
      try
        h.assert_is[Any tag](object', iter.next()?, case)
      else
        h.fail(case + ": too few elements")
      end
    end
    h.assert_false(iter.has_next(), case + ": too many elements")
    try
      iter.next()?
      h.fail(case + ": no error at the end")
    end
