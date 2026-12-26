use "pony_test"

class \nodoc\ iso _TestPromiseAddAny is UnitTest
  """
  The sum of two promises has both values, whichever comes first, if the type of
  the values is `Any`.
  """
  fun name(): String => "promises/Promise.add/any"

  fun apply(h: TestHelper) =>
    h.long_test(2_000_000_000)
    h.expect_action("left first: one two")
    h.expect_action("right first: one two")

    let left = Promise[Any val]
    let right = Promise[Any val]
    _expect(h, "left first", left + right)
    // The sum gets the value of `left` before that of `right`.
    left.next[None]({(_) => right("two") })
    left("one")

    let left' = Promise[Any val]
    let right' = Promise[Any val]
    _expect(h, "right first", left' + right')
    right'.next[None]({(_) => left'("one") })
    right'("two")

  fun _expect(
    h: TestHelper,
    case: String,
    sum: Promise[(Any val, Any val)])
  =>
    sum.next[None](
      {(values) =>
        match values
        | (let a: String, let b: String) =>
          h.complete_action(case + ": " + a + " " + b)
        else
          h.fail(case + ": a value is missing")
          h.complete(false)
        end
      })
