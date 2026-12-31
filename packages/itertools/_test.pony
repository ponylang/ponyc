use "collections"
use "pony_test"
use "time"

actor \nodoc\ Main is TestList
  new create(env: Env) => PonyTest(env, this)
  new make() => None

  fun tag tests(test: PonyTest) =>
    // Tests below function across all systems and are listed alphabetically
    test(_TestIterAll)
    test(_TestIterAny)
    test(_TestIterChain)
    test.property(_IterChainProperty)
    test(_TestIterChainDeepPath)
    test(_TestIterCollect)
    test(_TestIterCount)
    test(_TestIterCycle)
    test(_TestIterCycleEmpty)
    test(_TestIterDedup)
    test.property(_IterDedupProperty)
    test(_TestIterDedupDeepPath)
    test(_TestIterDedupEdgeCases)
    test(_TestIterDedupNoneElement)
    test(_TestIterEmpty)
    test(_TestIterEnum)
    test(_TestIterEphemeralCombined)
    test(_TestIterEphemeralKept)
    test(_TestIterEphemeralMapped)
    test(_TestIterEphemeralTrn)
    test(_TestIterEphemeralUnchanged)
    test(_TestIterFilter)
    test.property(_IterFilterProperty)
    test(_TestIterFilterDeepPath)
    test(_TestIterFilterEdgeCases)
    test(_TestIterFilterMap)
    test.property(_IterFilterMapProperty)
    test(_TestIterFilterMapDeepPath)
    test(_TestIterFilterMapEdgeCases)
    test(_TestIterFilterMapNoneElement)
    test(_TestIterFilterMapRaises)
    test(_TestIterFind)
    test(_TestIterFlatMap)
    test.property(_IterFlatMapProperty)
    test(_TestIterFlatMapDeepPath)
    test(_TestIterFold)
    test(_TestIterInterleave)
    test(_TestIterInterleaveShortest)
    test(_TestIterIntersperse)
    test(_TestIterIntersperseZero)
    test(_TestIterLast)
    test(_TestIterLastIsoAndTrn)
    test(_TestIterMaybe)
    test(_TestIterMaybeNoneElement)
    test(_TestIterMap)
    test(_TestIterNextOr)
    test(_TestIterNotAnyElement)
    test(_TestIterNth)
    test(_TestIterOnce)
    test(_TestIterRepeatValue)
    test(_TestIterRun)
    test(_TestIterRunDeepPath)
    test(_TestIterSourceNeverRaises)
    test(_TestIterSourceRaisesDeepPath)
    test(_TestIterSkip)
    test(_TestIterSkipWhile)
    test(_TestIterStepBy)
    test.property[_StepByInput](_IterStepByProperty)
    test(_TestIterStepByEdgeCases)
    test(_TestIterStepByNoneElement)
    test(_TestIterTake)
    test(_TestIterTakeWhile)
    test(_TestIterTakeWhileNoneElement)
    test(_TestIterUnique)
    test.property(_IterUniqueProperty)
    test(_TestIterUniqueDeepPath)
    test(_TestIterUniqueEdgeCases)
    test(_TestIterAnyElement)
    test(_TestIterMutableAnyElement)
    test(_TestIterZip)
    test(_TestIterZipCapabilities)

class \nodoc\ iso _TestIterChain is UnitTest
  fun name(): String => "itertools/Iter.chain"

  fun apply(h: TestHelper) =>
    let input0: Array[String] = Array[String]
    let input1 = ["a"; "b"; "c"]
    let input2 = ["d"; "e"; "f"]
    let expected = ["a"; "b"; "c"; "d"; "e"; "f"]
    var actual = Array[String]

    for x in Iter[String].chain([input1.values(); input2.values()].values()) do
      actual.push(x)
    end

    h.assert_array_eq[String](expected, actual)
    actual.clear()

    for x in
      Iter[String].chain(
        [input0.values(); input1.values(); input2.values()].values())
    do
      actual.push(x)
    end

    h.assert_array_eq[String](expected, actual)
    actual.clear()

    for x in
      Iter[String].chain(
        [input1.values(); input2.values(); input0.values()].values())
    do
      actual.push(x)
    end

    h.assert_array_eq[String](expected, actual)
    actual.clear()

    for x in Iter[String].chain([input0.values()].values()) do
      actual.push(x)
    end

    h.assert_array_eq[String](input0, actual)
    actual.clear()

    for x in Iter[String].chain([input0.values(); input0.values()].values()) do
      actual.push(x)
    end

    h.assert_array_eq[String](input0, actual)
    actual.clear()

    for x in Iter[String].chain(Array[Iterator[String]].values()) do
      actual.push(x)
    end

    h.assert_array_eq[String](input0, actual)
    actual.clear()

    h.assert_false(Iter[String].chain(Array[Iterator[String]].values()).has_next())

    let chain =
      Iter[String].chain(
        [input0.values(); input1.values(); input0.values()].values())
    h.assert_true(chain.has_next())
    try
      chain.next()?
      chain.next()?
      chain.next()?
      h.assert_false(chain.has_next())
    else
      h.fail()
    end

class \nodoc\ iso _TestIterRepeatValue is UnitTest
  fun name(): String => "itertools/Iter.repeat_value"

  fun apply(h: TestHelper) ? =>
    let repeater = Iter[String].repeat_value("a")
    for _ in Range[USize].till(0, 3) do
      h.assert_eq[String]("a", repeater.next()?)
    end

class \nodoc\ iso _TestIterAll is UnitTest
  fun name(): String => "itertools/Iter.all"

  fun apply(h: TestHelper) ? =>
    let input = [as I64: 1; 3; 6; 7; 9]
    let is_positive = {(n: I64): Bool => n > 0 }
    h.assert_true(Iter[I64](input.values()).all(is_positive))
    input(2)? = -6
    h.assert_false(Iter[I64](input.values()).all(is_positive))

class \nodoc\ iso _TestIterAny is UnitTest
  fun name(): String => "itertools/Iter.any"

  fun apply(h: TestHelper) ? =>
    let input = [as I64: -1; -3; 6; -7; -9]
    let is_positive = {(n: I64): Bool => n > 0 }
    h.assert_true(Iter[I64](input.values()).any(is_positive))
    input(2)? = -6
    h.assert_false(Iter[I64](input.values()).any(is_positive))

class \nodoc\ iso _TestIterCollect is UnitTest
  fun name(): String => "itertools/Iter.collect"

  fun apply(h: TestHelper) =>
    let input = [as I64: 1; 2; 3; 4; 5]
    h.assert_array_eq[I64](
      input,
      Iter[I64](input.values()).collect(Array[I64]))

class \nodoc\ iso _TestIterCount is UnitTest
  fun name(): String => "itertools/Iter.count"

  fun apply(h: TestHelper) =>
    let input1 = [as I64: 1; 2; 3; 4; 5]
    h.assert_eq[USize](
      input1.size(),
      Iter[I64](input1.values()).count())

    let input2 = Array[I64]
    h.assert_eq[USize](
      input2.size(),
      Iter[I64](input2.values()).count())

class \nodoc\ iso _TestIterCycle is UnitTest
  fun name(): String => "itertools/Iter.cycle"

  fun apply(h: TestHelper) =>
    let input = ["a"; "b"; "c"]
    let expected = ["a"; "b"; "c"; "a"; "b"; "c"; "a"; "b"; "c"; "a"]
    let actual: Array[String] = Array[String]

    let cycle = Iter[String](input.values()).cycle()
    h.assert_true(cycle.has_next())
    try
      actual.push(cycle.next()?) // 1 "a"
      actual.push(cycle.next()?) // 2 "b"
      actual.push(cycle.next()?) // 3 "c"
      h.assert_true(cycle.has_next())
      actual.push(cycle.next()?) // 4 "a" <= start first cached cycle
      actual.push(cycle.next()?) // 5 "b"
      actual.push(cycle.next()?) // 6 "c"
      h.assert_true(cycle.has_next())
      actual.push(cycle.next()?) // 7 "a" <= start second cached cycle
      actual.push(cycle.next()?) // 8 "b"
      actual.push(cycle.next()?) // 9 "c"
      actual.push(cycle.next()?) // 10 "a" <= start third cached cycle
    else
      h.fail()
    end

    h.assert_array_eq[String](expected, actual)

    // single-element source
    h.assert_array_eq[U64](
      [as U64: 1; 1; 1],
      Iter[U64]([as U64: 1].values()).cycle().take(3).collect(Array[U64]))

class \nodoc\ iso _TestIterCycleEmpty is UnitTest
  fun name(): String => "itertools/Iter.cycle empty"

  fun apply(h: TestHelper) =>
    let cy = Iter[U64](Array[U64].values()).cycle()
    h.assert_false(cy.has_next())
    h.assert_false(cy.has_next())
    h.assert_error({()? => Iter[U64](Array[U64].values()).cycle().next()? })
    h.assert_eq[USize](
      0,
      Iter[U64](Array[U64].values()).cycle().take(3).count())
    // chain advances past the empty cycle to the next iterator
    let empty_cycle = Iter[U64](Array[U64].values()).cycle()
    let after = [as U64: 7; 8].values()
    let chained =
      Iter[U64].chain(
        [as Iterator[U64]: empty_cycle; after].values())
    h.assert_eq[USize](2, chained.count())

primitive \nodoc\ _SameHash is HashFunction[USize]
  fun hash(x: USize): USize => 0
  fun eq(x: USize, y: USize): Bool => x == y

class \nodoc\ iso _TestIterDedup is UnitTest
  fun name(): String => "itertools/Iter.dedup"

  fun apply(h: TestHelper) ? =>
    let iter = Iter[USize]([as USize: 1; 1; 2; 3; 3; 2; 2].values()).dedup()
    let expected = [as USize: 1; 2; 3; 2]

    var i: USize = 0
    for v in iter do
      h.assert_eq[USize](v, expected(i)?)
      i = i + 1
    end

class \nodoc\ iso _TestIterEnum is UnitTest
  fun name(): String => "itertools/Iter.enum"

  fun apply(h: TestHelper) ? =>
    let input = ["a"; "b"; "c"]
    let expected = [as (USize, String): (0, "a"); (1, "b"); (2, "c")]

    let iter = Iter[String](input.values()).enum()

    var i: USize = 0
    for (n, s) in iter do
      h.assert_eq[USize](n, expected(i)?._1)
      h.assert_eq[String](s, expected(i)?._2)
      i = i + 1
    end
    h.assert_eq[USize](i, 3)

class \nodoc\ iso _TestIterFilter is UnitTest
  fun name(): String => "itertools/Iter.filter"

  fun apply(h: TestHelper) =>
    let input1 = ["ax"; "bxx"; "c"; "dx"; "exx"; "f"; "g"; "hx"]
    let input2 = ["ax"; "bxx"; "c"; "dx"; "exx"; "f"; "g"]
    let input3 = ["c"; "dx"; "exx"; "f"; "g"]
    let expected = ["c"; "f"; "g"]
    let actual = Array[String]

    let fn1 = {(x: String): Bool => x.size() == 1 }
    for x in Iter[String](input1.values()).filter(fn1) do
      actual.push(x)
    end

    h.assert_array_eq[String](actual, expected)
    actual.clear()

    let fn2 = {(x: String): Bool => x.size() == 1 }
    for x in Iter[String](input2.values()).filter(fn2) do
      actual.push(x)
    end

    h.assert_array_eq[String](actual, expected)
    actual.clear()

    let fn3 = {(x: String): Bool => x.size() == 1 }
    for x in Iter[String](input3.values()).filter(fn3) do
      actual.push(x)
    end

    h.assert_array_eq[String](actual, expected)

class \nodoc\ iso _TestIterFilterMap is UnitTest
  fun name(): String => "itertools/Iter.filter_map"

  fun apply(h: TestHelper) ? =>
    let input = ["1"; "2"; "cat"]
    let iter =
      Iter[String](input.values())
        .filter_map[I64](
          {(s: String): I64 ? =>
            (let i, let c) = s.read_int[I64]()?
            if c > 0 then i else error end
          })
    h.assert_eq[I64](1, iter.next()?)
    h.assert_eq[I64](2, iter.next()?)
    h.assert_false(iter.has_next())

class \nodoc\ iso _TestIterFind is UnitTest
  fun name(): String => "itertools/Iter.find"

  fun apply(h: TestHelper) ? =>
    let input = [as I64: 1; 2; 3; -4; 5]
    h.assert_error({() ? =>
      Iter[I64](input.values()).find({(x) => true }, 0)?
    })
    h.assert_error({() ? =>
      Iter[I64](input.values()).find({(x: I64): Bool => x == 0 })?
    })
    h.assert_eq[I64](-4, Iter[I64](input.values()).find({(x) => x < 0 })?)
    h.assert_error({() ? =>
      Iter[I64](input.values()).find({(x) => x < 0 }, 2)?
    })

    h.assert_eq[I64](5, Iter[I64](input.values()).find({(x) => x > 0 }, 4)?)

class \nodoc\ iso _TestIterFlatMap is UnitTest
  fun name(): String => "itertools/Iter.flat_map"

  fun apply(h: TestHelper) ? =>
    h.assert_array_eq[U8](
      Iter[String](["alpha"; "beta"; "gamma"].values())
        .flat_map[U8]({(s: String): Iterator[U8] => s.values() })
        .collect(Array[U8]),
      [ as U8:
        'a'; 'l'; 'p'; 'h'; 'a'; 'b'; 'e'; 't'; 'a'; 'g'; 'a'; 'm'; 'm'; 'a'])
    h.assert_array_eq[U8](
      Iter[String]([""; "ab"; ""].values())
        .flat_map[U8]({(s: String): Iterator[U8] => s.values() })
        .collect(Array[U8]),
      [as U8: 'a'; 'b'])
    h.assert_array_eq[U8](
      Iter[String](["ab"; ""; "cd"].values())
        .flat_map[U8]({(s: String): Iterator[U8] => s.values() })
        .collect(Array[U8]),
      [as U8: 'a'; 'b'; 'c'; 'd'])
    h.assert_array_eq[U8](
      Iter[String](["ab"; "cd"; ""].values())
        .flat_map[U8]({(s: String): Iterator[U8] => s.values() })
        .collect(Array[U8]),
      [as U8: 'a'; 'b'; 'c'; 'd'])

    let iter =
      Iter[U8](Range[U8].till(1, 3))
        .flat_map[U8]({(n): Iterator[U8] => Range[U8].till(0, n) })
    h.assert_eq[U8](0, iter.next()?)
    h.assert_eq[U8](0, iter.next()?)
    h.assert_eq[U8](1, iter.next()?)
    h.assert_false(iter.has_next())

class \nodoc\ iso _TestIterFold is UnitTest
  fun name(): String => "itertools/Iter.fold"

  fun apply(h: TestHelper) =>
    let ns = [as I64: 1; 2; 3; 4; 5; 6]
    let sum = Iter[I64](ns.values()).fold[I64](0, {(sum, n) => sum + n })
    h.assert_eq[I64](sum, 21)

    h.assert_error({() ? =>
      Iter[I64](ns.values())
        .fold_partial[I64](0, {(acc, x) ? => error })?
    })

class \nodoc\ iso _TestIterInterleave is UnitTest
  fun name(): String => "itertools/Iter.interleave"

  fun apply(h: TestHelper) ? =>
    let iter =
      Iter[USize](Range[USize].till(0, 4))
        .interleave(Range[USize].till(4, 6))
    let expected = [as USize: 0; 4; 1; 5; 2; 3]

    var i: USize = 0
    for v in iter do
      h.assert_eq[USize](v, expected(i)?)
      i = i + 1
    end

class \nodoc\ iso _TestIterInterleaveShortest is UnitTest
  fun name(): String => "itertools/Iter.interleave_shortest"

  fun apply(h: TestHelper) ? =>
    let iter =
      Iter[USize](Range[USize].till(0, 4))
        .interleave_shortest(Range[USize].till(4, 6))
    let expected = [as USize: 0; 4; 1; 5; 2]

    var i: USize = 0
    for v in iter do
      h.assert_eq[USize](v, expected(i)?)
      i = i + 1
    end

class \nodoc\ iso _TestIterIntersperse is UnitTest
  fun name(): String => "itertools/Iter.intersperse"

  fun apply(h: TestHelper) ? =>
    let iter = Iter[USize](Range[USize].till(0, 3)).intersperse(8)
    let expected = [as USize: 0; 8; 1; 8; 2]

    var i: USize = 0
    for v in iter do
      h.assert_eq[USize](v, expected(i)?)
      i = i + 1
    end

class \nodoc\ iso _TestIterIntersperseZero is UnitTest
  fun name(): String => "itertools/Iter.intersperse/zero"

  fun apply(h: TestHelper) =>
    let result = Iter[USize](Range[USize].till(0, 3))
      .intersperse(8, 0).collect(Array[USize])
    h.assert_array_eq[USize]([as USize: 0; 8; 1; 8; 2], result)

class \nodoc\ iso _TestIterLast is UnitTest
  fun name(): String => "itertools/Iter.last"

  fun apply(h: TestHelper) ? =>
    let input1 = Array[I64]
    h.assert_error({() ? => Iter[I64](input1.values()).last()? })

    let input2 = [as I64: 1]
    h.assert_eq[I64](
      1,
      Iter[I64](input2.values()).last()?)

    let input3 = [as I64: 1; 2]
    h.assert_eq[I64](
      2,
      Iter[I64](input3.values()).last()?)

    let input4 = [as I64: 1; 2; 3]
    h.assert_eq[I64](
      3,
      Iter[I64](input4.values()).last()?)

class \nodoc\ iso _TestIterLastIsoAndTrn is UnitTest
  fun name(): String => "itertools/Iter.last with iso and trn values"

  fun apply(h: TestHelper) ? =>
    let a1: Array[_MutBox iso] ref =
      [recover iso _MutBox(1) end; recover iso _MutBox(2) end]
    let last_iso: _MutBox tag = Iter[_MutBox iso](a1.values()).last()?
    h.assert_true(last_iso is a1(1)?)

    let a2: Array[_MutBox trn] ref =
      [recover trn _MutBox(3) end; recover trn _MutBox(4) end]
    let last_trn: _MutBox box = Iter[_MutBox trn](a2.values()).last()?
    h.assert_eq[U64](4, last_trn.n)

class \nodoc\ iso _TestIterMap is UnitTest
  fun name(): String => "itertools/Iter.map"

  fun apply(h: TestHelper) =>
    let input = ["a"; "b"; "c"]
    let expected = ["ab"; "bb"; "cb"]
    let actual = Array[String]

    for x in Iter[String](input.values()).map[String]({(x) => x + "b" }) do
      actual.push(x)
    end

    h.assert_array_eq[String](actual, expected)

class \nodoc\ iso _TestIterNextOr is UnitTest
  fun name(): String => "itertools/Iter.next_or"

  fun apply(h: TestHelper) =>
    let input: (U64 | None) = 42
    var iter = Iter[U64].maybe(input)
    h.assert_true(iter.has_next())
    h.assert_eq[U64](42, iter.next_or(0))
    h.assert_false(iter.has_next())
    h.assert_eq[U64](0, iter.next_or(0))
    h.assert_error({()? => Iter[U64].maybe(None).next()? })

    iter = Iter[U64].maybe(None)
    h.assert_false(iter.has_next())
    h.assert_eq[U64](1, iter.next_or(1))

class \nodoc\ iso _TestIterNth is UnitTest
  fun name(): String => "itertools/Iter.nth"

  fun apply(h: TestHelper) ? =>
    let input = [as USize: 1; 2; 3]
    h.assert_eq[USize](
      1,
      Iter[USize](input.values()).nth(1)?)
    h.assert_eq[USize](
      2,
      Iter[USize](input.values()).nth(2)?)
    h.assert_eq[USize](
      3,
      Iter[USize](input.values()).nth(3)?)
    h.assert_error({()? => Iter[USize](input.values()).nth(0)? })
    h.assert_error({()? => Iter[USize](input.values()).nth(4)? })
    h.assert_error({()? =>
        Iter[U8](
          object is Iterator[U8]
            var c: U8 = 0
            fun ref has_next(): Bool => c < 5
            fun ref next(): U8 =>
              c = c + 1
          end).nth(6)?
    })

class \nodoc\ iso _TestIterRun is UnitTest
  fun name(): String => "itertools/Iter.run"

  fun apply(h: TestHelper) =>
    let actions =
      Map[String, Bool] .> concat(
        [ ("1", false)
          ("2", false)
          ("3", false)
          ("error", false) ].values())

    let xs = [as I64: 1; 2; 3]

    Iter[I64](xs.values())
      .map_stateful[None]({(x) => actions(x.string()) = true })
      .run()

    Iter[I64](
      object ref is Iterator[I64]
        fun ref has_next(): Bool => true
        fun ref next(): I64 ? => error
      end)
        .run({ref() => actions("error") = true })

    for (_, v) in actions.pairs() do h.assert_true(v) end

class \nodoc\ iso _TestIterSkip is UnitTest
  fun name(): String => "itertools/Iter.skip"

  fun apply(h: TestHelper) ? =>
    let input = [as I64: 1]
    h.assert_error({()? =>
      Iter[I64](input.values()).skip(1).next()?
    })
    input.push(2)
    h.assert_eq[I64](
      2,
      Iter[I64](input.values()).skip(1).next()?)
    input.push(3)
    h.assert_eq[I64](
      3,
      Iter[I64](input.values()).skip(2).next()?)

    h.assert_false(Iter[I64](input.values()).skip(4).has_next())

class \nodoc\ iso _TestIterSkipWhile is UnitTest
  fun name(): String => "itertools/Iter.skip_while"

  fun apply(h: TestHelper) ? =>
    let input = [as I64: -1; 0; 1; 2; 3]
    h.assert_eq[I64](
      1,
      Iter[I64](input.values()).skip_while({(x) => x <= 0 }).next()?)
    h.assert_eq[I64](
      -1,
      Iter[I64](input.values()).skip_while({(x) => x < -2 }).next()?)

class \nodoc\ iso _TestIterStepBy is UnitTest
  fun name(): String => "itertools/Iter.step_by"

  fun apply(h: TestHelper) ? =>
    let iter = Iter[USize](Range[USize].till(0, 10)).step_by(2)
    let expected = [as USize: 0; 2; 4; 6; 8]

    var i: USize = 0
    for v in iter do
      h.assert_eq[USize](v, expected(i)?)
      i = i + 1
    end

class \nodoc\ val _StepByInput
  let len: USize
  let step: USize

  new val create(len': USize, step': USize) =>
    len = len'
    step = step'

  fun string(): String iso^ =>
    let s = recover iso String end
    s.append("StepByInput(len=")
    s.append(len.string())
    s.append(", step=")
    s.append(step.string())
    s.append(")")
    consume s

class \nodoc\ iso _IterStepByProperty is Property[_StepByInput]
  fun name(): String => "itertools/Iter.step_by (property)"

  fun gen(): Generator[_StepByInput] =>
    Generators.map2[USize, USize, _StepByInput](
      Generators.usize(0, 20),
      Generators.usize(1, 5),
      {(len, step) => _StepByInput(len, step) })

  fun ref property(input: _StepByInput, h: PropertyHelper) =>
    let expected = Array[USize]
    var pos: USize = 0
    while pos < input.len do
      expected.push(pos)
      pos = pos + input.step
    end
    let actual =
      Iter[USize](Range[USize].till(0, input.len))
        .step_by(input.step)
        .collect(Array[USize])
    h.assert_array_eq[USize](expected, actual)

    // has_next() true must mean next() succeeds
    let iter =
      Iter[USize](Range[USize].till(0, input.len))
        .step_by(input.step)
    while iter.has_next() do
      try
        iter.next()?
      else
        h.fail("next() errored when has_next() was true" +
          " (len=" + input.len.string() +
          ", step=" + input.step.string() + ")")
        return
      end
    end
    h.assert_false(
      iter.has_next(),
      "has_next() true after exhausting step_by iterator")

class \nodoc\ iso _TestIterStepByEdgeCases is UnitTest
  fun name(): String => "itertools/Iter.step_by (edge cases)"

  fun apply(h: TestHelper) ? =>
    // empty source
    var result = Iter[USize](Array[USize].create().values())
      .step_by(2).collect(Array[USize])
    h.assert_eq[USize](0, result.size())

    // single element, step > source length
    result = Iter[USize]([as USize: 42].values())
      .step_by(2).collect(Array[USize])
    h.assert_array_eq[USize]([as USize: 42], result)

    // single element, step == 1
    result = Iter[USize]([as USize: 42].values())
      .step_by(1).collect(Array[USize])
    h.assert_array_eq[USize]([as USize: 42], result)

    // step_by(0) treated as step_by(1)
    result = Iter[USize]([as USize: 10; 20; 30].values())
      .step_by(0).collect(Array[USize])
    h.assert_array_eq[USize]([as USize: 10; 20; 30], result)

    // exact multiple: 4 elements, step 2
    result = Iter[USize]([as USize: 0; 1; 2; 3].values())
      .step_by(2).collect(Array[USize])
    h.assert_array_eq[USize]([as USize: 0; 2], result)

    // short remainder: 3 elements, step 2
    result = Iter[USize]([as USize: 0; 1; 2].values())
      .step_by(2).collect(Array[USize])
    h.assert_array_eq[USize]([as USize: 0; 2], result)

    // last() on short remainder
    h.assert_eq[USize](
      2, Iter[USize]([as USize: 0; 1; 2].values()).step_by(2).last()?)

    // has_next() false when fewer than step elements remain
    let it = Iter[USize]([as USize: 0; 1; 2].values()).step_by(2)
    h.assert_true(it.has_next())
    h.assert_eq[USize](0, it.next()?)
    h.assert_true(it.has_next())
    h.assert_eq[USize](2, it.next()?)
    h.assert_false(it.has_next())

    // has_next() is idempotent
    let it2 = Iter[USize]([as USize: 0; 1; 2; 3].values()).step_by(2)
    h.assert_true(it2.has_next())
    h.assert_true(it2.has_next())
    h.assert_eq[USize](0, it2.next()?)
    h.assert_true(it2.has_next())
    h.assert_true(it2.has_next())
    h.assert_eq[USize](2, it2.next()?)
    h.assert_false(it2.has_next())

    // empty iterator
    let e = Iter[USize](Array[USize].create().values()).step_by(3)
    h.assert_false(e.has_next())

class \nodoc\ iso _TestIterStepByNoneElement is UnitTest
  fun name(): String => "itertools/Iter.step_by (None element)"

  fun apply(h: TestHelper) ? =>
    let input = [as (USize | None): USize(0); None; USize(2); None; USize(4)]
    let iter = Iter[(USize | None)](input.values()).step_by(2)

    h.assert_true(iter.has_next())
    match iter.next()?
    | let u: USize => h.assert_eq[USize](0, u)
    else h.fail("expected USize(0) as first element")
    end

    h.assert_true(iter.has_next())
    match iter.next()?
    | let u: USize => h.assert_eq[USize](2, u)
    else h.fail("expected USize(2) as second element")
    end

    h.assert_true(iter.has_next())
    match iter.next()?
    | let u: USize => h.assert_eq[USize](4, u)
    else h.fail("expected USize(4) as third element")
    end

    h.assert_false(iter.has_next())

    // None-only source
    let iter2 = Iter[None]([as None: None; None; None].values()).step_by(2)
    h.assert_true(iter2.has_next())
    iter2.next()?
    h.assert_true(iter2.has_next())
    iter2.next()?
    h.assert_false(iter2.has_next())

class \nodoc\ iso _TestIterTake is UnitTest
  fun name(): String => "itertools/Iter.take"

  fun apply(h: TestHelper) =>
    h.long_test(Nanos.from_seconds(10))
    let take: USize = 3
    let input = ["a"; "b"; "c"; "d"; "e"]
    let expected = ["a"; "b"; "c"]
    var actual = Array[String]

    for x in Iter[String](input.values()).take(take) do
      actual.push(x)
    end

    h.assert_array_eq[String](expected, actual)

    let infinite =
      Iter[U64](
        object ref
          fun ref has_next(): Bool => true
          fun ref next(): U64 => 0
        end)

    h.assert_eq[USize](3, infinite.take(3).collect(Array[U64]).size())

    let short =
      Iter[U64](
        object is Iterator[U64]
          var counter: U64 = 0
          fun ref has_next(): Bool => false
          fun ref next(): U64^ => counter = counter + 1
        end)
    h.assert_eq[USize](0, short.take(10).collect(Array[U64]).size())

    h.complete(true)

class \nodoc\ iso _TestIterTakeWhile is UnitTest
  fun name(): String => "itertools/Iter.take_while"

  fun apply(h: TestHelper) ? =>
    let input = [as I64: -1; 0; 1; 2; 3]
    h.assert_array_eq[I64](
      [-1; 0],
      Iter[I64](input.values())
        .take_while({(x) => x < 1 })
        .collect(Array[I64]))
    h.assert_array_eq[I64](
      input,
      Iter[I64](input.values())
        .take_while({(x) => x < 4 })
        .collect(Array[I64]))
    h.assert_array_eq[I64](
      Array[I64],
      Iter[I64](input.values())
        .take_while({(x) ? => error })
        .collect(Array[I64]))

    let infinite =
      Iter[USize](Range[USize].till(0, 3))
        .cycle()
        .take_while({(n) => n < 2 })
    h.assert_eq[USize](0, infinite.next()?)
    h.assert_eq[USize](1, infinite.next()?)
    h.assert_false(infinite.has_next())

    // has_next() must not flip from false to true after predicate rejects
    let tw = Iter[U64]([as U64: 5; 1].values())
      .take_while({(x) => x < 3 })
    h.assert_false(tw.has_next())
    h.assert_false(tw.has_next())

    // after yielding accepted elements, rejection is permanent
    let tw2 = Iter[U64]([as U64: 1; 5; 1].values())
      .take_while({(x) => x < 3 })
    h.assert_eq[U64](1, tw2.next()?)
    h.assert_false(tw2.has_next())
    h.assert_false(tw2.has_next())

    // an error from the predicate or from the source is permanent too
    let tw3 = Iter[U64]([as U64: 5; 1].values())
      .take_while({(x) ? => if x == 5 then error else true end })
    h.assert_false(tw3.has_next())
    h.assert_false(tw3.has_next())
    let tw4 = Iter[U64]([as U64: 5; 1].values())
      .map[U64]({(x: U64): U64 ? => if x == 5 then error else x end })
      .take_while({(x) => true })
    h.assert_false(tw4.has_next())
    h.assert_false(tw4.has_next())

    // next() must error when predicate rejects first element
    h.assert_error(
      {()? =>
        Iter[U64]([as U64: 5; 1].values())
          .take_while({(x) => x < 3 })
          .next()?
      })

    // nth must not return a rejected element
    h.assert_error(
      {()? =>
        Iter[U64]([as U64: 5; 1].values())
          .take_while({(x) => x < 3 })
          .nth(1)?
      })

class \nodoc\ iso _TestIterUnique is UnitTest
  fun name(): String => "itertools/Iter.unique"

  fun apply(h: TestHelper) ? =>
    let iter = Iter[USize]([as USize: 1; 2; 1; 1; 3; 4; 1].values()).unique()
    let expected = [as USize: 1; 2; 3; 4]

    var i: USize = 0
    for v in iter do
      h.assert_eq[USize](v, expected(i)?)
      i = i + 1
    end

class \nodoc\ iso _TestIterZip is UnitTest
  fun name(): String => "itertools/Iter.zip"

  fun apply(h: TestHelper) =>
    let input1 = ["a"; "b"; "c"]
    let input2 = [as U32: 1; 2; 3; 4]
    let input3 = [as F32: 75.8; 90.1; 82.7; 13.4; 17.9]
    let input4 = [as I32: 51; 62; 73; 84]
    let input5 = [as USize: 14; 27; 39]

    let expected1 = ["a"; "b"; "c"]
    let expected2 = [as U32: 1; 2; 3]
    let expected3 = [as F32: 75.8; 90.1; 82.7]
    let expected4 = [as I32: 51; 62; 73]
    let expected5 = [as USize: 14; 27; 39]

    let actual1 = Array[String]
    let actual2 = Array[U32]
    let actual3 = Array[F32]
    let actual4 = Array[I32]
    let actual5 = Array[USize]

    for (a1, a2, a3, a4, a5) in
      Iter[String](input1.values())
        .zip4[U32, F32, I32, USize](
          input2.values(),
          input3.values(),
          input4.values(),
          input5.values())
    do
      actual1.push(a1)
      actual2.push(a2)
      actual3.push(a3)
      actual4.push(a4)
      actual5.push(a5)
    end

    h.assert_array_eq[String](expected1, actual1)
    h.assert_array_eq[U32](expected2, actual2)
    h.assert_array_eq[F32](expected3, actual3)
    h.assert_array_eq[I32](expected4, actual4)
    h.assert_array_eq[USize](expected5, actual5)

class \nodoc\ _MutBox
  var n: U64

  new create(n': U64) =>
    n = n'

class \nodoc\ iso _TestIterZipCapabilities is UnitTest
  fun name(): String => "itertools/Iter.zip capabilities"

  fun apply(h: TestHelper) ? =>
    let a1: Array[_MutBox iso] ref = [recover iso _MutBox(1) end]
    let a2: Array[_MutBox trn] ref = [recover trn _MutBox(2) end]
    let a3: Array[_MutBox iso] ref = [recover iso _MutBox(3) end]
    let a4: Array[_MutBox trn] ref = [recover trn _MutBox(4) end]
    let a5: Array[_MutBox iso] ref = [recover iso _MutBox(5) end]

    let z1: Iter[(_MutBox tag, _MutBox trn)] =
      Iter[_MutBox iso](a1.values()).zip[_MutBox trn](a2.values())
    let p1 = z1.next()?
    let p1_first: _MutBox tag = p1._1
    h.assert_true(p1_first is a1(0)?)

    let z1_mut: Iter[(_MutBox tag, _MutBox trn)] =
      Iter[_MutBox iso](a1.values()).zip[_MutBox trn](a2.values())
    (z1_mut.next()?._2).n = 20
    h.assert_eq[U64](20, a2(0)?.n)

    let z2: Iter[(_MutBox tag, _MutBox box, _MutBox iso)] =
      Iter[_MutBox iso](a1.values())
        .zip2[_MutBox trn, _MutBox iso](a2.values(), a3.values())
    (z2.next()?._3).n = 30
    h.assert_eq[U64](30, a3(0)?.n)

    let z3: Iter[(_MutBox tag, _MutBox box, _MutBox tag, _MutBox trn)] =
      Iter[_MutBox iso](a1.values())
        .zip3[_MutBox trn, _MutBox iso, _MutBox trn](
          a2.values(),
          a3.values(),
          a4.values())
    (z3.next()?._4).n = 40
    h.assert_eq[U64](40, a4(0)?.n)

    let z4: Iter[
      (_MutBox tag, _MutBox box, _MutBox tag, _MutBox box, _MutBox iso)] =
      Iter[_MutBox iso](a1.values())
        .zip4[_MutBox trn, _MutBox iso, _MutBox trn, _MutBox iso](
          a2.values(),
          a3.values(),
          a4.values(),
          a5.values())
    (z4.next()?._5).n = 50
    h.assert_eq[U64](50, a5(0)?.n)

class \nodoc\ iso _IterChainProperty is Property[Array[USize]]
  fun name(): String => "itertools/Iter.chain (property)"

  fun gen(): Generator[Array[USize]] =>
    Generators.array_of[USize](Generators.usize(0, 99))

  fun ref property(input: Array[USize], h: PropertyHelper) =>
    let third = input.size() / 3
    let a = Array[USize]
    let b = Array[USize]
    let c = Array[USize]
    for (i, v) in input.pairs() do
      if i < third then a.push(v)
      elseif i < (third * 2) then b.push(v)
      else c.push(v)
      end
    end
    let result =
      Iter[USize].chain(
        [a.values(); b.values(); c.values()].values())
        .collect(Array[USize])
    h.assert_array_eq[USize](input, result)

class \nodoc\ iso _IterDedupProperty is Property[Array[USize]]
  fun name(): String => "itertools/Iter.dedup (property)"

  fun gen(): Generator[Array[USize]] =>
    Generators.array_of[USize](Generators.usize(0, 5))

  fun ref property(input: Array[USize], h: PropertyHelper) =>
    let expected = Array[USize]
    var prev: (USize | None) = None
    for v in input.values() do
      let is_dup =
        match prev
        | let p: USize => p == v
        else false
        end
      if not is_dup then
        expected.push(v)
      end
      prev = v
    end
    let actual =
      Iter[USize](input.values()).dedup().collect(Array[USize])
    h.assert_array_eq[USize](expected, actual)

    var last: (USize | None) = None
    for v in actual.values() do
      match last
      | let l: USize =>
        h.assert_true(v != l, "consecutive duplicate in dedup output")
      end
      last = v
    end

    // has_next() must be false once all elements are consumed
    let iter = Iter[USize](input.values()).dedup()
    while iter.has_next() do
      try iter.next()? end
    end
    h.assert_false(
      iter.has_next(),
      "has_next() true after exhausting dedup iterator")

class \nodoc\ iso _IterFilterProperty is Property[Array[USize]]
  fun name(): String => "itertools/Iter.filter (property)"

  fun gen(): Generator[Array[USize]] =>
    Generators.array_of[USize](Generators.usize(0, 99))

  fun ref property(input: Array[USize], h: PropertyHelper) =>
    let expected = Array[USize]
    for v in input.values() do
      if (v % 3) == 0 then expected.push(v) end
    end
    let actual =
      Iter[USize](input.values())
        .filter({(x: USize): Bool => (x % 3) == 0 })
        .collect(Array[USize])
    h.assert_array_eq[USize](expected, actual)

class \nodoc\ iso _IterFilterMapProperty is Property[Array[USize]]
  fun name(): String => "itertools/Iter.filter_map (property)"

  fun gen(): Generator[Array[USize]] =>
    Generators.array_of[USize](Generators.usize(0, 99))

  fun ref property(input: Array[USize], h: PropertyHelper) =>
    let expected = Array[USize]
    for v in input.values() do
      if (v % 2) == 0 then expected.push(v * 2) end
    end
    let actual =
      Iter[USize](input.values())
        .filter_map[USize]({(x: USize): USize ? =>
          if (x % 2) == 0 then x * 2 else error end
        })
        .collect(Array[USize])
    h.assert_array_eq[USize](expected, actual)

class \nodoc\ iso _IterFlatMapProperty is Property[Array[USize]]
  fun name(): String => "itertools/Iter.flat_map (property)"

  fun gen(): Generator[Array[USize]] =>
    Generators.array_of[USize](Generators.usize(0, 4))

  fun ref property(input: Array[USize], h: PropertyHelper) =>
    let expected = Array[USize]
    for v in input.values() do
      for i in Range[USize].till(0, v) do expected.push(i) end
    end
    let actual =
      Iter[USize](input.values())
        .flat_map[USize](
          {(x: USize): Iterator[USize] => Range[USize].till(0, x) })
        .collect(Array[USize])
    h.assert_array_eq[USize](expected, actual)

class \nodoc\ iso _IterUniqueProperty is Property[Array[USize]]
  fun name(): String => "itertools/Iter.unique (property)"

  fun gen(): Generator[Array[USize]] =>
    Generators.array_of[USize](Generators.usize(0, 20))

  fun ref property(input: Array[USize], h: PropertyHelper) =>
    let expected = Array[USize]
    let seen = HashSet[USize, HashIs[USize]]
    for v in input.values() do
      if not seen.contains(v) then
        expected.push(v)
        seen.set(v)
      end
    end
    let actual =
      Iter[USize](input.values()).unique().collect(Array[USize])
    h.assert_array_eq[USize](expected, actual)

    // has_next() must be false once all elements are consumed
    let iter = Iter[USize](input.values()).unique()
    while iter.has_next() do
      try iter.next()? end
    end
    h.assert_false(
      iter.has_next(),
      "has_next() true after exhausting unique iterator")

class \nodoc\ iso _TestIterChainDeepPath is UnitTest
  fun name(): String => "itertools/Iter.chain (deep path)"

  fun apply(h: TestHelper) =>
    let n: USize = 1_000_000
    let outers = Array[Iterator[USize]](n + 1)
    for _ in Range[USize].till(0, n) do
      outers.push(Array[USize].create().values())
    end
    outers.push([as USize: 42].values())
    let result =
      Iter[USize].chain(outers.values()).collect(Array[USize])
    h.assert_eq[USize](1, result.size())
    h.assert_eq[USize](42, try result(0)? else 0 end)

class \nodoc\ iso _TestIterDedupDeepPath is UnitTest
  fun name(): String => "itertools/Iter.dedup (deep path)"

  fun apply(h: TestHelper) =>
    let n: USize = 1_000_000
    let input = Array[USize](n + 1)
    for _ in Range[USize].till(0, n) do input.push(0) end
    input.push(1)
    let result =
      Iter[USize](input.values()).dedup().collect(Array[USize])
    h.assert_array_eq[USize]([as USize: 0; 1], result)

class \nodoc\ iso _TestIterFilterDeepPath is UnitTest
  fun name(): String => "itertools/Iter.filter (deep path)"

  fun apply(h: TestHelper) =>
    let n: USize = 1_000_000
    let result =
      Iter[USize](Range[USize].till(0, n + 1))
        .filter({(x: USize): Bool => x == n })
        .collect(Array[USize])
    h.assert_eq[USize](1, result.size())
    h.assert_eq[USize](n, try result(0)? else 0 end)

class \nodoc\ iso _TestIterFilterMapDeepPath is UnitTest
  fun name(): String => "itertools/Iter.filter_map (deep path)"

  fun apply(h: TestHelper) =>
    let n: USize = 1_000_000
    let result =
      Iter[USize](Range[USize].till(0, n + 1))
        .filter_map[USize]({(x: USize): USize ? =>
          if x == n then x else error end
        })
        .collect(Array[USize])
    h.assert_eq[USize](1, result.size())
    h.assert_eq[USize](n, try result(0)? else 0 end)

class \nodoc\ iso _TestIterFlatMapDeepPath is UnitTest
  fun name(): String => "itertools/Iter.flat_map (deep path)"

  fun apply(h: TestHelper) =>
    let n: USize = 1_000_000
    let result =
      Iter[USize](Range[USize].till(0, n + 1))
        .flat_map[USize]({(x: USize): Iterator[USize] =>
          if x == n then Range[USize].till(0, 3)
          else Range[USize].till(0, 0)
          end
        })
        .collect(Array[USize])
    h.assert_array_eq[USize]([as USize: 0; 1; 2], result)

class \nodoc\ iso _TestIterUniqueDeepPath is UnitTest
  fun name(): String => "itertools/Iter.unique (deep path)"

  fun apply(h: TestHelper) =>
    let n: USize = 1_000_000
    let input = Array[USize](n + 1)
    for _ in Range[USize].till(0, n) do input.push(0) end
    input.push(1)
    let result =
      Iter[USize](input.values()).unique().collect(Array[USize])
    h.assert_array_eq[USize]([as USize: 0; 1], result)

class \nodoc\ iso _TestIterRunDeepPath is UnitTest
  fun name(): String => "itertools/Iter.run (deep path)"

  fun apply(h: TestHelper) =>
    let n: USize = 1_000_000
    let iter = Iter[USize](Range[USize].till(0, n))
    iter.run()
    h.assert_false(iter.has_next())

class \nodoc\ iso _TestIterDedupEdgeCases is UnitTest
  fun name(): String => "itertools/Iter.dedup (edge cases)"

  fun apply(h: TestHelper) ? =>
    var result = Iter[USize](Array[USize].create().values())
      .dedup().collect(Array[USize])
    h.assert_eq[USize](0, result.size())

    result = Iter[USize]([as USize: 1].values())
      .dedup().collect(Array[USize])
    h.assert_array_eq[USize]([as USize: 1], result)

    result = Iter[USize]([as USize: 1; 1; 1; 1; 1].values())
      .dedup().collect(Array[USize])
    h.assert_array_eq[USize]([as USize: 1], result)

    result = Iter[USize]([as USize: 1; 2; 3; 4; 5].values())
      .dedup().collect(Array[USize])
    h.assert_array_eq[USize]([as USize: 1; 2; 3; 4; 5], result)

    result = Iter[USize]([as USize: 1; 2; 1; 2; 1].values())
      .dedup().collect(Array[USize])
    h.assert_array_eq[USize]([as USize: 1; 2; 1; 2; 1], result)

    // has_next() must be false when only duplicates remain
    h.assert_eq[USize](
      0, Iter[USize]([as USize: 0; 0].values()).dedup().last()?)
    h.assert_eq[USize](
      1, Iter[USize]([as USize: 0; 1; 1; 1].values()).dedup().last()?)

    let d = Iter[USize]([as USize: 0; 0].values()).dedup()
    h.assert_true(d.has_next())
    h.assert_eq[USize](0, d.next()?)
    h.assert_false(d.has_next())

    // has_next() is idempotent
    let d2 = Iter[USize]([as USize: 1; 1; 2].values()).dedup()
    h.assert_true(d2.has_next())
    h.assert_true(d2.has_next())
    h.assert_eq[USize](1, d2.next()?)
    h.assert_true(d2.has_next())
    h.assert_true(d2.has_next())
    h.assert_eq[USize](2, d2.next()?)
    h.assert_false(d2.has_next())

    // empty iterator
    let e = Iter[USize](Array[USize].create().values()).dedup()
    h.assert_false(e.has_next())

class \nodoc\ iso _TestIterFilterEdgeCases is UnitTest
  fun name(): String => "itertools/Iter.filter (edge cases)"

  fun apply(h: TestHelper) =>
    var result = Iter[USize](Array[USize].create().values())
      .filter({(x: USize): Bool => true })
      .collect(Array[USize])
    h.assert_eq[USize](0, result.size())

    result = Iter[USize]([as USize: 1].values())
      .filter({(x: USize): Bool => true })
      .collect(Array[USize])
    h.assert_array_eq[USize]([as USize: 1], result)

    result = Iter[USize]([as USize: 1].values())
      .filter({(x: USize): Bool => false })
      .collect(Array[USize])
    h.assert_eq[USize](0, result.size())

    result = Iter[USize]([as USize: 1; 2; 3; 4; 5].values())
      .filter({(x: USize): Bool => true })
      .collect(Array[USize])
    h.assert_array_eq[USize]([as USize: 1; 2; 3; 4; 5], result)

    result = Iter[USize]([as USize: 1; 2; 3; 4; 5].values())
      .filter({(x: USize): Bool => false })
      .collect(Array[USize])
    h.assert_eq[USize](0, result.size())

class \nodoc\ iso _TestIterFilterMapEdgeCases is UnitTest
  fun name(): String => "itertools/Iter.filter_map (edge cases)"

  fun apply(h: TestHelper) =>
    var result = Iter[USize](Array[USize].create().values())
      .filter_map[USize]({(x: USize): USize => x })
      .collect(Array[USize])
    h.assert_eq[USize](0, result.size())

    result = Iter[USize]([as USize: 1; 2; 3].values())
      .filter_map[USize]({(x: USize): USize => x * 2 })
      .collect(Array[USize])
    h.assert_array_eq[USize]([as USize: 2; 4; 6], result)

    result = Iter[USize]([as USize: 1; 2; 3].values())
      .filter_map[USize]({(x: USize): USize ? => error })
      .collect(Array[USize])
    h.assert_eq[USize](0, result.size())

    result = Iter[USize]([as USize: 0; 1; 2; 3; 4].values())
      .filter_map[USize]({(x: USize): USize ? =>
        if (x % 2) == 0 then x else error end
      })
      .collect(Array[USize])
    h.assert_array_eq[USize]([as USize: 0; 2; 4], result)

class \nodoc\ iso _TestIterUniqueEdgeCases is UnitTest
  fun name(): String => "itertools/Iter.unique (edge cases)"

  fun apply(h: TestHelper) ? =>
    var result = Iter[USize](Array[USize].create().values())
      .unique().collect(Array[USize])
    h.assert_eq[USize](0, result.size())

    result = Iter[USize]([as USize: 1].values())
      .unique().collect(Array[USize])
    h.assert_array_eq[USize]([as USize: 1], result)

    result = Iter[USize]([as USize: 1; 1; 1; 1; 1].values())
      .unique().collect(Array[USize])
    h.assert_array_eq[USize]([as USize: 1], result)

    result = Iter[USize]([as USize: 1; 2; 3; 4; 5].values())
      .unique().collect(Array[USize])
    h.assert_array_eq[USize]([as USize: 1; 2; 3; 4; 5], result)

    result = Iter[USize]([as USize: 1; 2; 3; 1; 2; 3].values())
      .unique().collect(Array[USize])
    h.assert_array_eq[USize]([as USize: 1; 2; 3], result)

    // has_next() must be false when only duplicates remain
    h.assert_eq[USize](
      2, Iter[USize]([as USize: 1; 2; 1].values()).unique().last()?)
    h.assert_eq[USize](
      4,
      Iter[USize]([as USize: 1; 2; 3; 4; 1; 2; 3].values())
        .unique().last()?)

    let u = Iter[USize]([as USize: 1; 1; 1].values()).unique()
    h.assert_true(u.has_next())
    h.assert_eq[USize](1, u.next()?)
    h.assert_false(u.has_next())

    // has_next() is idempotent
    let u2 = Iter[USize]([as USize: 1; 2; 1; 2].values()).unique()
    h.assert_true(u2.has_next())
    h.assert_true(u2.has_next())
    h.assert_eq[USize](1, u2.next()?)
    h.assert_true(u2.has_next())
    h.assert_true(u2.has_next())
    h.assert_eq[USize](2, u2.next()?)
    h.assert_false(u2.has_next())

    // empty iterator
    let e = Iter[USize](Array[USize].create().values()).unique()
    h.assert_false(e.has_next())

class \nodoc\ iso _TestIterDedupNoneElement is UnitTest
  fun name(): String => "itertools/Iter.dedup (None element)"

  fun apply(h: TestHelper) ? =>
    let input = [as (USize | None): None; None; USize(1); None]
    let iter = Iter[(USize | None)](input.values()).dedup()

    h.assert_true(iter.has_next())
    match iter.next()?
    | None => None
    else h.fail("expected None as first element")
    end

    h.assert_true(iter.has_next())
    match iter.next()?
    | let n: USize => h.assert_eq[USize](1, n)
    else h.fail("expected USize(1) as second element")
    end

    h.assert_true(iter.has_next())
    match iter.next()?
    | None => None
    else h.fail("expected None as third element")
    end

    h.assert_false(iter.has_next())

    // Iter[None] — all elements are None, should dedup to one
    let iter2 = Iter[None]([as None: None; None; None].values()).dedup()
    h.assert_true(iter2.has_next())
    iter2.next()?
    h.assert_false(iter2.has_next())

class \nodoc\ iso _TestIterTakeWhileNoneElement is UnitTest
  fun name(): String => "itertools/Iter.take_while (None element)"

  fun apply(h: TestHelper) ? =>
    let input = [as (USize | None): USize(1); None; USize(2)]
    let iter = Iter[(USize | None)](input.values())
      .take_while({(x) => true })

    h.assert_true(iter.has_next())
    match iter.next()?
    | let n: USize => h.assert_eq[USize](1, n)
    else h.fail("expected USize(1)")
    end

    h.assert_true(iter.has_next())
    match iter.next()?
    | None => None
    else h.fail("expected None")
    end

    h.assert_true(iter.has_next())
    match iter.next()?
    | let n: USize => h.assert_eq[USize](2, n)
    else h.fail("expected USize(2)")
    end

    h.assert_false(iter.has_next())

class \nodoc\ iso _TestIterMaybe is UnitTest
  """
  A generic function can pass on an optional value, and the type of the value
  can be narrower than the type of the items.
  """
  fun name(): String => "itertools/Iter.maybe"

  fun apply(h: TestHelper) ? =>
    let generic = _optional[U8](7)
    h.assert_true(generic.has_next())
    h.assert_eq[U8](7, generic.next()?)
    h.assert_false(generic.has_next())
    h.assert_false(_optional[U8](None).has_next())

    let narrower = Iter[Stringable val].maybe[U8](7)
    h.assert_true(narrower.has_next())
    h.assert_eq[String]("7", narrower.next()?.string())
    h.assert_false(narrower.has_next())
    h.assert_false(Iter[Stringable val].maybe[U8](None).has_next())

    // `None` is a `Stringable`, so it's an item.
    let none = Iter[Stringable val].maybe(None)
    h.assert_eq[String]("None", none.next()?.string())

  fun _optional[A: Any #share](value: (A | None)): Iter[A] =>
    Iter[A].maybe(value)

class \nodoc, nosupertype\ _NotAny
  """
  A type that isn't an `Any`.
  """

class \nodoc\ iso _TestIterNotAnyElement is UnitTest
  """
  The iterators that keep an element work if its type isn't an `Any`.
  """
  fun name(): String => "itertools/Iter (elements that aren't an Any)"

  fun apply(h: TestHelper) ? =>
    let a: _NotAny ref = _NotAny
    let b: _NotAny ref = _NotAny
    let make =
      {ref(): Iter[_NotAny] =>
        Iter[_NotAny]([as _NotAny ref: a; b; b].values())
      }

    let one = Iter[_NotAny].once(a)
    h.assert_true(one.has_next())
    h.assert_true(one.next()? is a)
    h.assert_false(one.has_next())

    let filtered = make().filter({(x) => true })
    h.assert_true(filtered.has_next())
    h.assert_true(filtered.next()? is a)
    h.assert_true(filtered.next()? is b)
    h.assert_eq[USize](1, filtered.count())

    h.assert_eq[USize](
      3, make().filter_map[_NotAny]({(x: _NotAny): _NotAny => x }).count())
    h.assert_eq[USize](2, make().dedup().count())
    h.assert_eq[USize](3, make().skip_while({(x) => false }).count())
    h.assert_eq[USize](2, make().step_by(2).count())
    h.assert_eq[USize](3, make().take_while({(x) => true }).count())
    h.assert_eq[USize](2, make().unique().count())

class \nodoc\ _Numbers is Iterator[USize]
  """
  The numbers from 0 up to `size`, without `size`. `next` never raises an error,
  and goes on after the end.
  """
  let _size: USize
  var _n: USize = 0

  new create(size: USize) => _size = size

  fun ref has_next(): Bool => _n < _size

  fun ref next(): USize => _n = _n + 1

class \nodoc\ iso _TestIterSourceNeverRaises is UnitTest
  """
  The iterators end where `has_next` of their source says so, and not where its
  `next` raises an error.
  """
  fun name(): String => "itertools/Iter (source never raises)"

  fun apply(h: TestHelper) =>
    let make = {(): Iter[USize] => Iter[USize](_Numbers(4)) }
    _check(h, "filter", make().filter({(x) => true }), [0; 1; 2; 3])
    _check(
      h, "filter_map", make().filter_map[USize]({(x) => x }), [0; 1; 2; 3])
    _check(h, "dedup", make().dedup(), [0; 1; 2; 3])
    _check(h, "dedup, same hash", make().dedup[_SameHash](), [0; 1; 2; 3])
    _check(h, "skip_while", make().skip_while({(x) => x < 2 }), [2; 3])
    _check(h, "step_by", make().step_by(3), [0; 3])
    _check(h, "take_while", make().take_while({(x) => true }), [0; 1; 2; 3])
    _check(h, "take_while, false", make().take_while({(x) => x < 2 }), [0; 1])
    _check(h, "unique", make().unique(), [0; 1; 2; 3])
    // `step_by` doesn't read past the end.
    let numbers = _Numbers(4)
    Iter[USize](numbers).step_by(3).count()
    h.assert_eq[USize](4, numbers.next())

    // `intersperse` goes on after the end too.
    _check(
      h,
      "intersperse, take_while",
      Iter[USize]([as USize: 1; 2].values())
        .intersperse(8)
        .take_while({(x) => true }),
      [1; 8; 2])

  fun _check(
    h: TestHelper,
    case: String,
    iter: Iter[USize],
    expected: Array[USize])
  =>
    let actual = Array[USize]
    // One more than the elements, in case the iterator doesn't end.
    while iter.has_next() and (actual.size() <= expected.size()) do
      try actual.push(iter.next()?) end
    end
    h.assert_array_eq[USize](expected, actual, case)

class \nodoc\ iso _TestIterSourceRaisesDeepPath is UnitTest
  """
  `has_next` goes past any number of errors from the iterator that it reads
  from.
  """
  fun name(): String => "itertools/Iter (deep path, source raises)"

  fun apply(h: TestHelper) =>
    let last: USize = 1_000_000
    let make =
      {(): Iter[USize] =>
        Iter[USize](Range[USize].till(0, last + 1))
          .map[USize]({(x: USize): USize ? =>
            if x == last then x else error end
          })
      }

    h.assert_eq[USize](1, make().filter({(x) => true }).count())
    h.assert_eq[USize](1, make().filter_map[USize]({(x) => x }).count())
    h.assert_eq[USize](1, make().dedup().count())
    h.assert_eq[USize](1, make().step_by(1).count())
    h.assert_eq[USize](1, make().unique().count())

    // An error while `step_by` skips elements doesn't end it.
    h.assert_array_eq[USize](
      [0; 2; 5],
      Iter[USize](Range[USize].till(0, 6))
        .map[USize]({(x: USize): USize ? => if x == 1 then error else x end })
        .step_by(3)
        .collect(Array[USize]))

class \nodoc\ iso _TestIterMaybeNoneElement is UnitTest
  fun name(): String => "itertools/Iter.maybe (None element)"

  fun apply(h: TestHelper) ? =>
    let iter = Iter[(USize | None)].maybe(None)
    h.assert_true(iter.has_next())
    match iter.next()?
    | None => None
    else h.fail("expected None element")
    end
    h.assert_false(iter.has_next())

    let iter2 = Iter[(USize | None)].maybe(USize(42))
    h.assert_true(iter2.has_next())
    match iter2.next()?
    | let n: USize => h.assert_eq[USize](42, n)
    else h.fail("expected USize(42)")
    end
    h.assert_false(iter2.has_next())

class \nodoc\ iso _TestIterEmpty is UnitTest
  fun name(): String => "itertools/Iter.empty"

  fun apply(h: TestHelper) =>
    h.assert_false(Iter[USize].empty().has_next())
    h.assert_error({()? => Iter[USize].empty().next()? })
    h.assert_error({()? => Iter[Stringable ref].empty().next()? })
    h.assert_error({()? => Iter[_Box iso^].empty().next()? })

class \nodoc\ iso _TestIterOnce is UnitTest
  """
  The iterator returns its item one time. The item can be a `val`, `ref`, `iso`
  or `trn`.
  """
  fun name(): String => "itertools/Iter.once"

  fun apply(h: TestHelper) ? =>
    let number = Iter[USize].once(7)
    h.assert_true(number.has_next())
    h.assert_eq[USize](7, number.next()?)
    h.assert_false(number.has_next())
    try
      number.next()?
      h.fail("next gave the item twice")
    end

    let none = Iter[(USize | None)].once(None)
    h.assert_true(none.has_next())
    h.assert_is[(USize | None)](None, none.next()?)
    h.assert_false(none.has_next())

    // `None` is a `Stringable` too.
    let text: String ref = String .> append("text")
    let mutable = Iter[Stringable ref].once(text)
    h.assert_true(mutable.has_next())
    h.assert_is[Any tag](text, mutable.next()?)
    h.assert_false(mutable.has_next())

    let unique: _Box iso = Iter[_Box iso^].once(_Box(3)).next()?
    unique.n = unique.n + 1
    h.assert_eq[USize](4, unique.n)

    let writable: _Box trn = Iter[_Box trn^].once(_Box(5)).next()?
    writable.n = writable.n + 1
    h.assert_eq[USize](6, writable.n)

class \nodoc\ iso _TestIterFilterMapNoneElement is UnitTest
  """
  `None` is a result like any other. Only an error skips an element.
  """
  fun name(): String => "itertools/Iter.filter_map (None element)"

  fun apply(h: TestHelper) ? =>
    let iter =
      Iter[USize]([as USize: 1; 2; 3].values())
        .filter_map[(USize | None)](
          {(x: USize): (USize | None) ? =>
            match x
            | 1 => error
            | 2 => None
            else x
            end
          })
    h.assert_is[(USize | None)](None, iter.next()?)
    h.assert_is[(USize | None)](USize(3), iter.next()?)
    h.assert_false(iter.has_next())

class \nodoc\ iso _TestIterFilterMapRaises is UnitTest
  """
  An error for the first, the last, or several elements in a row skips only
  those elements.
  """
  fun name(): String => "itertools/Iter.filter_map (errors)"

  fun apply(h: TestHelper) =>
    let input: Array[USize] val = [1; 2; 3; 4; 5; 6]
    let keep =
      {(x: USize): USize ? =>
        if (x == 3) or (x == 5) then x else error end
      }
    h.assert_array_eq[USize](
      [3; 5],
      Iter[USize](input.values())
        .filter_map[USize](keep)
        .collect(Array[USize]))

    let calls = Array[USize]
    h.assert_array_eq[USize](
      [3; 5],
      Iter[USize](input.values())
        .filter_map_stateful[USize](
          {ref(x: USize): USize ? =>
            calls.push(x)
            keep(x)?
          })
        .collect(Array[USize]))
    h.assert_array_eq[USize](input, calls)

class \nodoc\ _Box
  var n: USize

  new iso create(n': USize) => n = n'

class \nodoc\ _Boxes is Iterator[_Box iso^]
  """
  Makes a new _Box for each number from 1 to `size`.
  """
  let _size: USize
  var _n: USize = 0

  new create(size: USize) => _size = size

  fun ref has_next(): Bool => _n < _size

  fun ref next(): _Box iso^ ? =>
    if _n == _size then error end
    _n = _n + 1
    _Box(_n)

primitive \nodoc\ _SumBoxes
  fun apply(iter: Iter[_Box iso^]): USize =>
    iter.fold[USize](0, {(sum: USize, b: _Box iso): USize => sum + b.n })

class \nodoc\ iso _TestIterEphemeralMapped is UnitTest
  """
  The function takes each element as an iso, and can return an iso^.
  """
  fun name(): String => "itertools/Iter (iso^ elements, mapped)"

  fun apply(h: TestHelper) ? =>
    h.assert_eq[USize](10, _SumBoxes(_iter()))
    h.assert_true(_iter().all({(b: _Box iso): Bool => b.n > 0 }))
    h.assert_false(_iter().any({(b: _Box iso): Bool => b.n > 4 }))
    h.assert_eq[USize](4, _iter().collect(Array[_Box iso]).size())
    h.assert_eq[USize](
      10,
      _iter().fold_partial[USize](
        0,
        {(sum: USize, b: _Box iso): USize ? =>
          if b.n == 0 then error end
          sum + b.n
        })?)
    h.assert_eq[USize](
      20,
      _SumBoxes(_iter().map[_Box iso^]({(b: _Box iso): _Box iso^ =>
        b.n = b.n * 2
        consume b
      })))
    h.assert_eq[USize](
      20,
      _SumBoxes(_iter().map_stateful[_Box iso^](
        object ref
          var last: USize = 0

          // Adds the number of the box before to each.
          fun ref apply(b: _Box iso): _Box iso^ =>
            last = last + b.n
            b.n = last
            consume b
        end)))
    h.assert_eq[USize](
      7,
      _SumBoxes(_iter().filter_map[_Box iso^]({(b: _Box iso)
        : _Box iso^ ?
      =>
        if b.n > 2 then consume b else error end
      })))
    h.assert_eq[USize](
      7,
      _SumBoxes(_iter().filter_map_stateful[_Box iso^](
        {ref(b: _Box iso): _Box iso^ ? =>
          if b.n > 2 then consume b else error end
        })))
    // 1, then 1 and 2, then 1 to 3, then 1 to 4.
    h.assert_eq[USize](
      20,
      _SumBoxes(_iter().flat_map[_Box iso^]({(b: _Box iso)
        : Iterator[_Box iso^]
      =>
        _Boxes(b.n)
      })))

  fun _iter(): Iter[_Box iso^] => Iter[_Box iso^](_Boxes(4))

class \nodoc\ iso _TestIterEphemeralKept is UnitTest
  """
  These methods show an element to a function, or keep it until the next call.
  The function can use it only as a tag.
  """
  fun name(): String => "itertools/Iter (iso^ elements, kept)"

  fun apply(h: TestHelper) ? =>
    let always = {(b: _Box tag): Bool => true }
    let never = {(b: _Box tag): Bool => false }

    h.assert_eq[USize](4, _iter().filter(always).count())
    h.assert_eq[USize](0, _iter().filter(never).count())
    h.assert_eq[USize](
      4, _iter().filter_stateful({ref(b: _Box tag): Bool => true }).count())
    h.assert_eq[USize](4, _iter().skip_while(never).count())
    h.assert_eq[USize](0, _iter().skip_while(always).count())
    h.assert_eq[USize](4, _iter().take_while(always).count())
    h.assert_eq[USize](0, _iter().take_while(never).count())
    // Each box is another object.
    h.assert_eq[USize](4, _iter().dedup().count())
    h.assert_eq[USize](4, _iter().unique().count())
    h.assert_error({()? => Iter[_Box iso^](_Boxes(4)).find(never)? })
    // The second box is the last that `find` takes from the iterator.
    let rest = _iter()
    rest.find(always, 2)?
    h.assert_eq[USize](2, rest.count())

    let unused: _Box iso = _Box(9)
    let unused': _Box tag = unused
    h.assert_isnt[_Box tag](unused', _iter().next_or(consume unused))
    let last: _Box iso = _Box(9)
    let same: _Box tag = last
    h.assert_is[_Box tag](
      same, Iter[_Box iso^](_Boxes(0)).next_or(consume last))

  fun _iter(): Iter[_Box iso^] => Iter[_Box iso^](_Boxes(4))

class \nodoc\ iso _TestIterEphemeralUnchanged is UnitTest
  """
  These methods give the elements to the program, and don't use them.
  """
  fun name(): String => "itertools/Iter (iso^ elements, unchanged)"

  fun apply(h: TestHelper) ? =>
    h.assert_eq[USize](7, _SumBoxes(_iter().skip(2)))
    h.assert_eq[USize](3, _SumBoxes(_iter().take(2)))
    h.assert_eq[USize](2, _iter().step_by(2).count())
    let third: _Box iso = _iter().nth(3)?
    h.assert_eq[USize](3, third.n)
    h.assert_eq[USize](9, _iter().cycle().take(9).count())
    h.assert_eq[USize](4, _iter().enum[USize]().count())
    h.assert_eq[USize](5, _iter().interleave_shortest(_Boxes(2)).count())

  fun _iter(): Iter[_Box iso^] => Iter[_Box iso^](_Boxes(4))

class \nodoc\ _TrnBoxes is Iterator[_Box trn^]
  """
  Makes a new _Box for each number from 1 to 4.
  """
  let _boxes: _Boxes = _Boxes(4)

  fun ref has_next(): Bool => _boxes.has_next()

  fun ref next(): _Box trn^ ? => _boxes.next()?

class \nodoc\ iso _TestIterEphemeralTrn is UnitTest
  """
  A function that gets an element that the iterator still has can read it.
  """
  fun name(): String => "itertools/Iter (trn^ elements)"

  fun apply(h: TestHelper) ? =>
    let small = {(b: _Box box): Bool => b.n < 3 }

    h.assert_eq[USize](2, _iter().filter(small).count())
    h.assert_eq[USize](2, _iter().skip_while(small).count())
    h.assert_eq[USize](2, _iter().take_while(small).count())
    h.assert_eq[USize](2, _iter().find(small, 2)?.n)
    h.assert_eq[USize](4, _iter().dedup().count())
    h.assert_eq[USize](4, _iter().unique().count())
    h.assert_eq[USize](
      20,
      _iter()
        .map[_Box trn^](
          {(b: _Box trn): _Box trn^ =>
            b.n = b.n * 2
            consume b
          })
        .fold[USize](0, {(sum: USize, b: _Box trn): USize => sum + b.n }))

  fun _iter(): Iter[_Box trn^] => Iter[_Box trn^](_TrnBoxes)

class \nodoc\ iso _TestIterEphemeralCombined is UnitTest
  """
  An element of a zipped iterator is a tuple. Only its last member is an iso^.
  """
  fun name(): String => "itertools/Iter (iso^ elements, combined)"

  fun apply(h: TestHelper) =>
    // Boxes 1 to 3, because the second iterator has three.
    h.assert_eq[USize](
      6,
      _iter().zip[_Box iso^](_Boxes(3))
        .fold[USize](
          0,
          {(sum: USize, p: (_Box tag, _Box iso)): USize =>
            (let a, let b) = consume p
            sum + b.n
          }))
    h.assert_eq[USize](
      12,
      _iter().zip2[USize, _Box iso^]([as USize: 1; 2; 3].values(), _Boxes(3))
        .fold[USize](
          0,
          {(sum: USize, p: (_Box tag, USize, _Box iso)): USize =>
            (let a, let n, let b) = consume p
            sum + n + b.n
          }))
    h.assert_eq[USize](
      3,
      _iter().zip3[_Box iso^, _Box iso^, _Box iso^](
        _Boxes(3), _Boxes(5), _Boxes(6)).count())
    h.assert_eq[USize](
      3,
      _iter().zip4[_Box iso^, _Box iso^, _Box iso^, _Box iso^](
        _Boxes(3), _Boxes(5), _Boxes(6), _Boxes(7)).count())
    h.assert_eq[USize](
      16,
      _SumBoxes(Iter[_Box iso^].chain(
        [as Iterator[_Box iso^]: _Boxes(4); _Boxes(3)].values())))
    h.assert_eq[USize](7, _iter().interleave(_Boxes(3)).count())

  fun _iter(): Iter[_Box iso^] => Iter[_Box iso^](_Boxes(4))
