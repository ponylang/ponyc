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
