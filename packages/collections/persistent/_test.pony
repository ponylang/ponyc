use "pony_test"
use mut = "collections"

actor \nodoc\ Main is TestList
  new create(env: Env) => PonyTest(env, this)
  new make() => None

  fun tag tests(test: PonyTest) =>
    run_tests(test)

  fun tag run_tests(test: PonyTest) =>
    // Tests below function across all systems and are listed alphabetically
    test(_TestListApply)
    test(_TestListConcat)
    test(_TestListDrop)
    test(_TestListDropWhile)
    test(_TestListEveryExists)
    test(_TestListFilter)
    test(_TestListFlatMap)
    test(_TestListFold)
    test(_TestListFrom)
    test(_TestListLong)
    test(_TestListMap)
    test(_TestListPartition)
    test(_TestListPrepend)
    test(_TestListTake)
    test(_TestListTakeWhile)
    test(_TestListValues)
    test(_TestMap)
    test(_TestMapDefaultHash)
    test(_TestMapEmptyIteratorContract)
    test(_TestMapNoneValue)
    test(_TestMapRemoveAbsentKey)
    test(_TestSet)
    test(_TestSetRemoveAbsent)
    test(_TestVec)
    test(_TestVecContains)
    test(_TestVecFind)
    test(_TestVecIterators)
    test(_TestVecRemoveOverrun)
    test(_TestVecReverse)
    test(_TestVecSlice)
    test.property(_ListIteratorsProperty)
    test.property(_ListLawsProperty)
    test.property(_ListModelProperty)
    test.property(_MapIteratorsProperty)
    test.property(_MapModelProperty)
    test.property(_MapStructureProperty)
    test.property(_VecFindContainsProperty)
    test.property(_VecIteratorsProperty)
    test.property(_VecLawsProperty)
    test.property(_VecModelProperty)
    test.property(_VecStructureProperty)

class \nodoc\ iso _TestListPrepend is UnitTest
  fun name(): String => "collections/persistent/List (prepend)"

  fun apply(h: TestHelper) ? =>
    let a = Lists[U32].empty()
    let b = Lists[U32].cons(1, Lists[U32].empty())
    let c = Lists[U32].cons(2, b)
    let d = c.prepend(3)
    let e = a.prepend(10)

    h.assert_eq[USize](a.size(), 0)
    h.assert_eq[USize](b.size(), 1)
    h.assert_eq[USize](c.size(), 2)
    h.assert_eq[USize](d.size(), 3)
    h.assert_eq[USize](e.size(), 1)

    h.assert_eq[U32](b.head()?, 1)
    h.assert_eq[USize](b.tail()?.size(), 0)
    h.assert_eq[U32](c.head()?, 2)
    h.assert_eq[USize](c.tail()?.size(), 1)
    h.assert_eq[U32](d.head(), 3)
    h.assert_eq[USize](d.tail().size(), 2)
    h.assert_eq[U32](e.head(), 10)
    h.assert_eq[USize](e.tail().size(), 0)

class \nodoc\ iso _TestListFrom is UnitTest
  fun name(): String => "collections/persistent/Lists (from)"

  fun apply(h: TestHelper) ? =>
    let l1 = Lists[U32].from([1; 2; 3].values())
    h.assert_eq[USize](l1.size(), 3)
    h.assert_eq[U32](l1.head()?, 1)

class \nodoc\ iso _TestListApply is UnitTest
  fun name(): String => "collections/persistent/List (apply)"

  fun apply(h: TestHelper) ? =>
    let l1 = Lists[U32]([1; 2; 3])
    h.assert_eq[U32](l1(0)?, 1)
    h.assert_eq[U32](l1(1)?, 2)
    h.assert_eq[U32](l1(2)?, 3)
    h.assert_error({() ? => l1(3)? })
    h.assert_error({() ? => l1(4)? })

    let l2 = Lists[U32].empty()
    h.assert_error({() ? => l2(0)? })

class \nodoc\ iso _TestListValues is UnitTest
  fun name(): String => "collections/persistent/List (values)"

  fun apply(h: TestHelper) ? =>
    let iter = Lists[U32]([1; 2; 3]).values()
    h.assert_true(iter.has_next())
    h.assert_eq[U32](iter.next()?, 1)
    h.assert_true(iter.has_next())
    h.assert_eq[U32](iter.next()?, 2)
    h.assert_true(iter.has_next())
    h.assert_eq[U32](iter.next()?, 3)
    h.assert_false(iter.has_next())
    h.assert_false(try iter.next()?; true else false end)
    h.assert_false(iter.has_next())
    h.assert_false(try iter.next()?; true else false end)

class \nodoc\ iso _TestListConcat is UnitTest
  fun name(): String => "collections/persistent/List (concat)"

  fun apply(h: TestHelper) ? =>
    let l1 = Lists[U32]([1; 2; 3])
    let l2 = Lists[U32]([4; 5; 6])
    let l3 = l1.concat(l2)
    let l4 = l3.reverse()
    h.assert_eq[USize](l3.size(), 6)
    h.assert_true(Lists[U32].eq(l3, Lists[U32]([1; 2; 3; 4; 5; 6]))?)
    h.assert_true(Lists[U32].eq(l4, Lists[U32]([6; 5; 4; 3; 2; 1]))?)

    let l5 = Lists[U32].empty()
    let l6 = l5.reverse()
    let l7 = l6.concat(l1)
    h.assert_eq[USize](l6.size(), 0)
    h.assert_true(Lists[U32].eq(l7, Lists[U32]([1; 2; 3]))?)

    let l8 = Lists[U32]([1])
    let l9 = l8.reverse()
    h.assert_true(Lists[U32].eq(l9, Lists[U32]([1]))?)

class \nodoc\ iso _TestListLong is UnitTest
  """
  Every transformation, over a list long enough that one stack frame per
  element would exhaust the stack.

  These used to recurse once per element. A Pony stack overflow is not an
  error a caller can catch: it takes the runtime down, and every actor with
  it. Nothing here would have failed on that, because no other example test
  in this file builds a list long enough for recursion depth to matter.

  200_000 is about five times the length that overflowed an 8 MB stack. A
  machine with a larger stack raises that length, so a regression shows up as
  the test binary dying rather than as a failed assertion.
  """
  fun name(): String => "collections/persistent/List (long list)"

  fun apply(h: TestHelper) ? =>
    let n: USize = 200_000
    let source = Array[USize](n)
    for i in _Range[USize].till(0, n) do source.push(i) end

    // `Lists.apply` reverses, so building the list exercises `reverse`
    let l = Lists[USize](source)
    h.assert_eq[USize](l.size(), n)
    h.assert_eq[USize](l(0)?, 0, "apply, first")
    h.assert_eq[USize](l(n - 1)?, n - 1, "apply, last")

    h.assert_eq[USize](l.reverse()(0)?, n - 1, "reverse")
    h.assert_eq[USize](l.map[USize]({(x) => x + 1 })(0)?, 1, "map")
    h.assert_eq[USize](l.filter({(x) => (x % 2) == 0 }).size(), n / 2, "filter")
    h.assert_eq[USize](
      l.fold[USize]({(acc, x) => acc + 1 }, 0), n, "fold")
    h.assert_true(l.every({(x) => x < n }), "every")
    h.assert_true(l.exists({(x) => x == (n - 1) }), "exists")
    h.assert_eq[USize](l.concat(l).size(), n * 2, "concat")
    h.assert_eq[USize](
      l.flat_map[USize]({(x) => Lists[USize]([x]) }).size(), n, "flat_map")
    h.assert_eq[USize](l.take(n).size(), n, "take")
    h.assert_eq[USize](
      l.take_while({(x) => true }).size(), n, "take_while")
    h.assert_eq[USize](l.drop(1).size(), n - 1, "drop")

    (let hits, let misses) = l.partition({(x) => (x % 2) == 0 })
    h.assert_eq[USize](hits.size(), n / 2, "partition, hits")
    h.assert_eq[USize](misses.size(), n / 2, "partition, misses")

    l.for_each({(x) => None })

    // `eq` walks both lists, and was not tail called even in a release build
    h.assert_true(Lists[USize].eq[USize](l, Lists[USize](source))?, "eq")

class \nodoc\ iso _TestListMap is UnitTest
  fun name(): String => "collections/persistent/Lists (map)"

  fun apply(h: TestHelper) ? =>
    let l5 = Lists[U32]([1; 2; 3]).map[U32]({(x) => x * 2 })
    h.assert_true(Lists[U32].eq(l5, Lists[U32]([2; 4; 6]))?)

class \nodoc\ iso _TestListFlatMap is UnitTest
  fun name(): String => "collections/persistent/Lists (flat_map)"

  fun apply(h: TestHelper) ? =>
    let f = {(x: U32): List[U32] => Lists[U32]([x - 1; x; x + 1]) }
    let l6 = Lists[U32]([2; 5; 8]).flat_map[U32](f)
    h.assert_true(Lists[U32].eq(l6, Lists[U32]([1; 2; 3; 4; 5; 6; 7; 8; 9]))?)

class \nodoc\ iso _TestListFilter is UnitTest
  fun name(): String => "collections/persistent/Lists (filter)"

  fun apply(h: TestHelper) ? =>
    let is_even = {(x: U32): Bool => (x % 2) == 0 }
    let l7 = Lists[U32]([1; 2; 3; 4; 5; 6; 7; 8]).filter(is_even)
    h.assert_true(Lists[U32].eq(l7, Lists[U32]([2; 4; 6; 8]))?)

class \nodoc\ iso _TestListFold is UnitTest
  fun name(): String => "collections/persistent/Lists (fold)"

  fun apply(h: TestHelper) ? =>
    let add = {(acc: U32, x: U32): U32 => acc + x }
    let value = Lists[U32]([1; 2; 3]).fold[U32](add, 0)
    h.assert_eq[U32](value, 6)

    let double_and_prepend =
      {(acc: List[U32], x: U32): List[U32] => acc.prepend(x * 2) }
    let l8 =
      Lists[U32]([1; 2; 3]).fold[List[U32]](
        double_and_prepend, Lists[U32].empty())
    h.assert_true(Lists[U32].eq(l8, Lists[U32]([6; 4; 2]))?)

class \nodoc\ iso _TestListEveryExists is UnitTest
  fun name(): String => "collections/persistent/Lists (every, exists)"

  fun apply(h: TestHelper) =>
    let is_even = {(x: U32): Bool => (x % 2) == 0 }
    let l9 = Lists[U32]([4; 2; 10])
    let l10 = Lists[U32]([1; 1; 3])
    let l11 = Lists[U32]([1; 1; 2])
    let l12 = Lists[U32]([2; 2; 3])
    let l13 = Lists[U32].empty()
    h.assert_eq[Bool](l9.every(is_even), true)
    h.assert_eq[Bool](l10.every(is_even), false)
    h.assert_eq[Bool](l11.every(is_even), false)
    h.assert_eq[Bool](l12.every(is_even), false)
    h.assert_eq[Bool](l13.every(is_even), true)
    h.assert_eq[Bool](l9.exists(is_even), true)
    h.assert_eq[Bool](l10.exists(is_even), false)
    h.assert_eq[Bool](l11.exists(is_even), true)
    h.assert_eq[Bool](l12.exists(is_even), true)
    h.assert_eq[Bool](l13.exists(is_even), false)

class \nodoc\ iso _TestListPartition is UnitTest
  fun name(): String => "collections/persistent/Lists (partition)"

  fun apply(h: TestHelper) ? =>
    let is_even = {(x: U32): Bool => (x % 2) == 0 }
    let l = Lists[U32]([1; 2; 3; 4; 5; 6])
    (let hits, let misses) = l.partition(is_even)
    h.assert_true(Lists[U32].eq(hits, Lists[U32]([2; 4; 6]))?)
    h.assert_true(Lists[U32].eq(misses, Lists[U32]([1; 3; 5]))?)

class \nodoc\ iso _TestListDrop is UnitTest
  fun name(): String => "collections/persistent/List (drop)"

  fun apply(h: TestHelper) ? =>
    let l = Lists[String](["a"; "b"; "c"; "d"; "e"])
    let l2 = Lists[U32]([1; 2])
    let empty = Lists[String].empty()
    h.assert_true(Lists[String].eq(l.drop(3), Lists[String](["d"; "e"]))?)
    h.assert_true(Lists[U32].eq(l2.drop(3), Lists[U32].empty())?)
    h.assert_true(Lists[String].eq(empty.drop(3), Lists[String].empty())?)

class \nodoc\ iso _TestListDropWhile is UnitTest
  fun name(): String => "collections/persistent/List (drop_while)"

  fun apply(h: TestHelper) ? =>
    let is_even = {(x: U32): Bool => (x % 2) == 0 }
    let l = Lists[U32]([4; 2; 6; 1; 3; 4; 6])
    let empty = Lists[U32].empty()
    h.assert_true(
      Lists[U32].eq(l.drop_while(is_even), Lists[U32]([1; 3; 4; 6]))?)
    h.assert_true(Lists[U32].eq(empty.drop_while(is_even), Lists[U32].empty())?)

class \nodoc\ iso _TestListTake is UnitTest
  fun name(): String => "collections/persistent/List (take)"

  fun apply(h: TestHelper) ? =>
    let l = Lists[String](["a"; "b"; "c"; "d"; "e"])
    let l2 = Lists[U32]([1; 2])
    let empty = Lists[String].empty()
    h.assert_true(Lists[String].eq(l.take(3), Lists[String](["a"; "b"; "c"]))?)
    h.assert_true(Lists[U32].eq(l2.take(3), Lists[U32]([1; 2]))?)
    h.assert_true(Lists[String].eq(empty.take(3), Lists[String].empty())?)

class \nodoc\ iso _TestListTakeWhile is UnitTest
  fun name(): String => "collections/persistent/List (take_while)"

  fun apply(h: TestHelper) ? =>
    let is_even = {(x: U32): Bool => (x % 2) == 0 }
    let l = Lists[U32]([4; 2; 6; 1; 3; 4; 6])
    let empty = Lists[U32].empty()
    h.assert_true(Lists[U32].eq(l.take_while(is_even), Lists[U32]([4; 2; 6]))?)
    h.assert_true(Lists[U32].eq(empty.take_while(is_even), Lists[U32].empty())?)

class \nodoc\ iso _TestMap is UnitTest
  fun name(): String =>
    "collections/persistent/Map (update, remove, concat, add, sub)"

  fun apply(h: TestHelper) ? =>
    let m1 = Map[String,U32]
    h.assert_error({() ? => m1("a")? })
    let s1 = m1.size()
    h.assert_eq[USize](s1, 0)

    let m2 = m1("a") = 5
    let m3 = m2("b") = 10
    let m4 = m3("a") = 4
    let m5 = m4("c") = 0
    h.assert_eq[U32](m2("a")?, 5)
    h.assert_eq[U32](m3("b")?, 10)
    h.assert_eq[U32](m4("a")?, 4)
    h.assert_eq[U32](m5("c")?, 0)

    let vs = [as (String, U32): ("a", 2); ("b", 3); ("d", 4); ("e", 5)]
    let m6 = Map[String,U32].concat(vs.values())
    let m7 = m6("a") = 10
    h.assert_eq[U32](m6("a")?, 2)
    h.assert_eq[U32](m6("b")?, 3)
    h.assert_eq[U32](m6("d")?, 4)
    h.assert_eq[U32](m6("e")?, 5)
    h.assert_eq[U32](m7("a")?, 10)
    h.assert_eq[U32](m7("b")?, 3)
    h.assert_eq[U32](m7("a")?, 10)
    let m8 = m7.remove("a")?
    h.assert_error({() ? => m8("a")? })
    h.assert_eq[U32](m8("b")?, 3)
    h.assert_eq[U32](m8("d")?, 4)
    h.assert_eq[U32](m8("e")?, 5)
    let m9 = m7.remove("e")?
    h.assert_error({() ? => m9("e")? })
    h.assert_eq[U32](m9("b")?, 3)
    h.assert_eq[U32](m9("d")?, 4)
    let m10 = m9.remove("b")?.remove("d")?
    h.assert_error({() ? => m10("b")? })
    h.assert_error({() ? => m10("d")? })

    let m11 = m10 + ("b", 3)
    h.assert_eq[U32](m11("b")?, 3)
    let m12 = m11 - "b"
    h.assert_error({() ? => m12("b")? })

    var map = Map[USize, None]
    for n in _Range[USize].till(0, 100) do
      try
        map(USize.max_value())?
        h.fail("expected error for nonexistent key")
        return
      end
      map = map.update(n, None)
    end

class \nodoc\ iso _TestMapNoneValue is UnitTest
  fun name(): String => "collections/persistent/Map (None values)"

  fun apply(h: TestHelper) ? =>
    // Verify that maps with value types including None work correctly.
    // This is the exact scenario from issue #4833.
    var m = Map[String, (String | None)]
    m = m("a") = "hello"
    m = m("b") = None
    m = m("c") = "world"

    // apply returns non-None values correctly
    h.assert_eq[String](m("a")? as String, "hello")
    h.assert_eq[String](m("c")? as String, "world")

    // apply returns the stored None for keys mapped to None
    h.assert_true(m("b")? is None)

    // apply raises for nonexistent keys
    h.assert_error({() ? => m("missing")? })

    // contains returns true for keys mapped to None
    h.assert_true(m.contains("b"))

    // contains returns true for keys mapped to non-None
    h.assert_true(m.contains("a"))

    // contains returns false for missing keys
    h.assert_false(m.contains("missing"))

    // get_or_else returns the stored None, not the alt value
    h.assert_true(m.get_or_else("b", "alt") is None)

    // get_or_else returns the alt for genuinely missing keys
    h.assert_eq[String](
      m.get_or_else("missing", "alt") as String, "alt")

    // remove works on keys mapped to None
    let m2 = m.remove("b")?
    h.assert_false(m2.contains("b"))
    h.assert_error({() ? => m2("b")? })
    h.assert_eq[USize](m2.size(), 2)

class \nodoc\ iso _TestSet is UnitTest
  fun name(): String => "collections/persistent/Set"

  fun apply(h: TestHelper) =>
    let a = Set[USize] + 1 + 2 + 3
    let b = Set[USize] + 2 + 3 + 4

    h.assert_false(a == b)
    h.assert_true(a != b)

    h.assert_false(a.contains(4))
    h.assert_true((a + 4).contains(4))

    h.assert_true(a.contains(3))
    h.assert_false((a - 3).contains(3))

    h.assert_true((a or b) == (Set[USize] + 1 + 2 + 3 + 4))
    h.assert_true((b or a) == (Set[USize] + 1 + 2 + 3 + 4))
    h.assert_true((a and b) == (Set[USize] + 2 + 3))
    h.assert_true((b and a) == (Set[USize] + 2 + 3))
    h.assert_true((a xor b) == (Set[USize] + 1 + 4))
    h.assert_true((b xor a) == (Set[USize] + 1 + 4))
    h.assert_true(a.without(b) == (Set[USize] + 1))
    h.assert_true(b.without(a) == (Set[USize] + 4))

class \nodoc\ iso _TestVec is UnitTest
  fun name(): String => "collections/persistent/Vec"

  fun apply(h: TestHelper) ? =>
    var v = Vec[USize]
    let n: USize = 33_000 // resize up to 4 levels in depth

    // push
    for i in _Range[USize].till(0, n) do
      v = v.push(i)
      h.assert_eq[USize](v(i)?, i)
    end

    // update
    for i in _Range[USize].till(0, n) do
      v = v.update(i, -i)?
      h.assert_eq[USize](v(i)?, -i)
    end

    var idx: USize = 0
    for num in v.values() do
      h.assert_eq[USize](num, -idx)
      idx = idx + 1
    end
    h.assert_eq[USize](v.size(), idx)

    // pop
    for i in _Range[USize].till(0, n) do
      v = v.pop()?
      h.assert_error({() ? => v(n - i)? })
      h.assert_eq[USize](v.size(), n - i - 1)
    end

    // concat
    v = Vec[USize].concat(_Range[USize].till(0, n))
    for i in _Range[USize].till(0, n) do
      h.assert_eq[USize](v(i)?, i)
    end

    // insert
    let insert_idx: USize = 14
    v = v.insert(insert_idx, 9999)?
    h.assert_eq[USize](v(insert_idx - 1)?, insert_idx - 1)
    h.assert_eq[USize](v(insert_idx)?, 9999)
    h.assert_eq[USize](v(insert_idx + 1)?, insert_idx)
    h.assert_eq[USize](v.size(), n + 1)
    h.assert_error({() ? => v.insert(v.size(), 0)? })
    h.assert_error({() ? => v.insert(-1, 0)? })

    // delete
    v = v.delete(insert_idx)?
    h.assert_eq[USize](v(insert_idx - 1)?, insert_idx - 1)
    h.assert_eq[USize](v(insert_idx)?, insert_idx)
    h.assert_eq[USize](v.size(), n)
    h.assert_error({() ? => v.delete(v.size())? })
    h.assert_error({() ? => v.delete(-1)? })

    // remove
    v = v.remove(0, 1)?
    h.assert_eq[USize](v(0)?, 1)
    h.assert_eq[USize](v(1)?, 2)
    h.assert_eq[USize](v.size(), n - 1)

    v = v.remove(10, 10)?
    h.assert_eq[USize](v(9)?, 10)
    h.assert_eq[USize](v(10)?, 21)
    h.assert_eq[USize](v(n - 12)?, n - 1)
    h.assert_eq[USize](v.size(), n - 11)

class \nodoc\ iso _TestVecIterators is UnitTest
  fun name(): String => "collections/persistent/Vec (iterators)"

  fun apply(h: TestHelper) ? =>
    let n: USize = 33_000 // resize up to 4 levels in depth
    var vec = Vec[USize]
    for i in _Range[USize].till(0, n) do vec = vec.push(i) end
    var c = vec.size()
    for (i, v) in vec.pairs() do
      c = c - 1
      h.assert_eq[USize](v, vec(i)?)
    end
    h.assert_eq[USize](c, 0)

class \nodoc\ iso _TestVecFind is UnitTest
  fun name(): String => "collections/persistent/Vec (find)"

  fun apply(h: TestHelper) ? =>
    // 1_100 elements fill 34 leaf nodes and leave 12 in the tail, so the
    // search crosses the boundary between the root trie and the tail.
    let n: USize = 1_100
    let v = Vec[USize].concat(_Range[USize].till(0, n))

    // each value is found at its own index
    for i in _Range[USize].till(0, n) do
      h.assert_eq[USize](v.find(i)?, i)
    end

    // the search starts at offset
    h.assert_eq[USize](v.find(5, 5)?, 5)
    h.assert_error({() ? => v.find(5, 6)? })
    h.assert_eq[USize](v.find(n - 1, n - 1)?, n - 1)

    // a value that is never matched raises an error
    h.assert_error({() ? => v.find(n)? })
    h.assert_error({() ? => v.find(0, n)? })
    h.assert_error({() ? => Vec[USize].find(0)? })

    // nth counts appearances from offset, starting at zero
    let period: USize = 4
    var repeats = Vec[USize]
    for i in _Range[USize].till(0, n) do repeats = repeats.push(i % period) end
    for k in _Range[USize].till(0, n / period) do
      h.assert_eq[USize](repeats.find(1, 0, k)?, 1 + (k * period))
    end
    h.assert_error({() ? => repeats.find(1, 0, n / period)? })

    // the predicate is applied as predicate(element, value)
    let successor = {(l: USize, r: USize): Bool => l == (r + 1) }
    h.assert_eq[USize](v.find(5, 0, 0, successor)?, 6)

class \nodoc\ iso _TestVecContains is UnitTest
  fun name(): String => "collections/persistent/Vec (contains)"

  fun apply(h: TestHelper) =>
    h.assert_false(Vec[USize].contains(0))

    // 1_100 elements fill 34 leaf nodes and leave 12 in the tail, so the
    // search crosses the boundary between the root trie and the tail.
    let n: USize = 1_100
    let v = Vec[USize].concat(_Range[USize].till(0, n))

    for i in _Range[USize].till(0, n) do
      h.assert_true(v.contains(i))
    end
    h.assert_false(v.contains(n))
    h.assert_false(v.contains(-1))

    // the predicate is applied as predicate(element, value)
    let successor = {(l: USize, r: USize): Bool => l == (r + 1) }
    h.assert_true(v.contains(0, successor))
    h.assert_false(v.contains(n - 1, successor))

class \nodoc\ iso _TestVecSlice is UnitTest
  fun name(): String => "collections/persistent/Vec (slice)"

  fun apply(h: TestHelper) ? =>
    // 1_100 elements fill 34 leaf nodes and leave 12 in the tail, so the tail
    // begins at index 1_088.
    let n: USize = 1_100
    let tail_offset = (n / 32) * 32
    let v = Vec[USize].concat(_Range[USize].till(0, n))

    // the default range copies the whole vector
    let all = v.slice()
    h.assert_eq[USize](all.size(), n)
    for i in _Range[USize].till(0, n) do
      h.assert_eq[USize](all(i)?, i)
    end

    // an interior range begins at from and stops before to
    let mid = v.slice(10, 20)
    h.assert_eq[USize](mid.size(), 10)
    for i in _Range[USize].till(0, 10) do
      h.assert_eq[USize](mid(i)?, 10 + i)
    end

    // a range spanning the root/tail boundary
    let edge = v.slice(tail_offset - 2, tail_offset + 2)
    h.assert_eq[USize](edge.size(), 4)
    for i in _Range[USize].till(0, 4) do
      h.assert_eq[USize](edge(i)?, (tail_offset - 2) + i)
    end

    // step skips elements
    let stepped = v.slice(0, 10, 3)
    h.assert_eq[USize](stepped.size(), 4)
    h.assert_eq[USize](stepped(0)?, 0)
    h.assert_eq[USize](stepped(1)?, 3)
    h.assert_eq[USize](stepped(2)?, 6)
    h.assert_eq[USize](stepped(3)?, 9)

    // to saturates at the size of the vector
    h.assert_eq[USize](v.slice(n - 5, n + 100).size(), 5)

    // ranges that select nothing give an empty vector
    h.assert_eq[USize](v.slice(5, 5).size(), 0)
    h.assert_eq[USize](v.slice(20, 10).size(), 0)
    h.assert_eq[USize](v.slice(n).size(), 0)
    h.assert_eq[USize](Vec[USize].slice().size(), 0)

class \nodoc\ iso _TestVecRemoveOverrun is UnitTest
  """
  `remove` pops `n` elements off the end before it shifts the survivors down.
  When fewer than `n` elements follow `i`, the pop takes elements the caller
  never named and the shift loop is empty, so they are not put back. `size`
  is reduced to match, which is why nothing downstream reveals a discrepancy.

  The count is saturated rather than rejected, matching `Array.remove`, which
  this method is named after, and `slice`, which already documents a saturated
  range. The two methods must agree on what remove means; a mismatch with
  `Array.remove` on the same contents is a failure.
  """
  fun name(): String => "collections/persistent/Vec (remove overrun)"

  fun apply(h: TestHelper) ? =>
    // a size that stays inside the tail, so a failure is about the arithmetic
    // rather than about which trie level it landed on
    _check(h, 5, 4, 3)?  // one element follows i, three named
    _check(h, 5, 3, 3)?  // two follow, three named
    _check(h, 5, 4, 4)?
    _check(h, 5, 0, 99)? // every element named and then some
    _check(h, 5, 4, 1)?  // exactly reaches the end, no overrun
    _check(h, 5, 1, 2)?  // wholly inside, the case that already worked
    _check(h, 5, 2, 0)?  // removes nothing

    // and across a level boundary, where the pop walks the trie rather than
    // the tail
    _check(h, 33, 32, 8)?
    _check(h, 1056, 1050, 100)?

    // `i` itself out of bounds still raises: saturating the count does not
    // make an out of range start acceptable
    let v = _VecGen.build([as USize: 0; 1; 2])
    h.assert_error({() ? => v.remove(3, 1)? }, "i == size")
    h.assert_error({() ? => v.remove(9, 1)? }, "i past size")
    h.assert_error({() ? => Vec[USize].remove(0, 1)? }, "empty vec")

  fun _check(h: TestHelper, size: USize, i: USize, n: USize) ? =>
    let elements = Array[USize](size)
    for x in _Range[USize].till(0, size) do elements.push(x) end

    let expected = Array[USize](size) .> append(elements)
    expected.remove(i, n)

    let got = _VecCheck.contents(_VecGen.build(elements).remove(i, n)?)

    let at: String val =
      " (size " + size.string() + ", remove(" + i.string() + ", " +
        n.string() + "))"
    h.assert_eq[USize](expected.size(), got.size(), "size" + at)
    h.assert_array_eq[USize](expected, got, "contents" + at)

class \nodoc\ iso _TestVecReverse is UnitTest
  fun name(): String => "collections/persistent/Vec (reverse)"

  fun apply(h: TestHelper) ? =>
    // 1_100 elements fill 34 leaf nodes and leave 12 in the tail, so the
    // reversed vector is read from both the root trie and the tail.
    let n: USize = 1_100
    let v = Vec[USize].concat(_Range[USize].till(0, n))

    let r = v.reverse()
    h.assert_eq[USize](r.size(), n)
    for i in _Range[USize].till(0, n) do
      h.assert_eq[USize](r(i)?, (n - 1) - i)
    end

    // reversing twice restores the original order
    let rr = r.reverse()
    h.assert_eq[USize](rr.size(), n)
    for i in _Range[USize].till(0, n) do
      h.assert_eq[USize](rr(i)?, i)
    end

    // the vector reversed from is left alone
    for i in _Range[USize].till(0, n) do
      h.assert_eq[USize](v(i)?, i)
    end

    let one = Vec[USize].push(7).reverse()
    h.assert_eq[USize](one.size(), 1)
    h.assert_eq[USize](one(0)?, 7)

    h.assert_eq[USize](Vec[USize].reverse().size(), 0)

type _ListAction is (U8, USize, USize)
  """
  One generated operation: an operation tag and two arguments whose meaning
  depends on the tag.
  """

primitive \nodoc\ _ListGen
  fun sizes(): Generator[USize] =>
    """
    Sizes small enough that a sequence of operations stays cheap, with the
    empty and single element lists drawn often because they are where the
    `Nil` and `Cons` halves of the union meet.
    """
    Generators.frequency[USize](
      [ as WeightedGenerator[USize]:
        (5, Generators.usize(0, 20))
        (3, Generators.usize(0, 200))
        (2, Generators.one_of[USize]([as USize: 0; 1; 2; 3])) ])

  fun contents(): Generator[Array[USize]] =>
    """
    Elements are drawn from a small range so that repeats are common, which is
    what the predicates and `eq` need to be interesting.
    """
    sizes().flat_map[Array[USize]](
      {(n: USize): Generator[Array[USize]] =>
        Generators.seq_of[USize, Array[USize]](Generators.usize(0, 9), n, n)
      })

  fun build(elements: ReadSeq[USize]): List[USize] =>
    """
    Build with `prepend` alone, walking the source backwards. Everything else
    that could build a list is under test, so this depends on the one
    operation that cannot reorder anything.
    """
    var l: List[USize] = Nil[USize]
    var i = elements.size()
    while i > 0 do
      i = i - 1
      try l = l.prepend(elements(i)?) end
    end
    l

primitive \nodoc\ _ListCheck
  fun contents(l: List[USize]): Array[USize] =>
    """
    Read a list out through `head` and `tail`, which the example based tests
    cover, so that the transformations and the iterator can be checked against
    it rather than against themselves.
    """
    let out = Array[USize](l.size())
    var cur: List[USize] = l
    try
      while cur.is_non_empty() do
        out.push(cur.head()?)
        cur = cur.tail()?
      end
    end
    out

  fun drain(l: List[USize]): (Array[USize], Bool) =>
    """
    Drain `values()` through `has_next` and `next` rather than a `for` loop.
    The `for` sugar turns an error from `next` into a `break`, so a `for` loop
    cannot tell an exhausted iterator from one that raised.

    The returned flag is true when `next` raised while `has_next` was still
    true, or when `has_next` stayed true past the number of elements the list
    holds. Both are the same contract violation.
    """
    let out = Array[USize](l.size())
    let it = l.values()
    let limit = l.size() + 2
    while it.has_next() do
      if out.size() >= limit then return (out, true) end
      try out.push(it.next()?) else return (out, true) end
    end
    (out, false)

class \nodoc\ iso _ListModelProperty is Property[(USize, Array[_ListAction])]
  """
  Apply a generated sequence of operations to a `List` and to an `Array` used
  as a model, then check that the two hold the same elements.

  Each sample enables a random subset of the operations, so that sequences
  which only ever grow the list are drawn as well as sequences that shrink it
  back to `Nil` and build it up again.
  """
  fun name(): String => "collections/persistent/List (property: model)"

  fun gen(): Generator[(USize, Array[_ListAction])] =>
    Generators.usize(0, 255)
      .flat_map[(USize, Array[_ListAction])](
        {(bits: USize): Generator[(USize, Array[_ListAction])] =>
          // `prepend` is always enabled; with no way to add elements a sample
          // exercises nothing
          let config = bits or 1
          let ops = Array[U8]
          for op in _Range[U8].till(0, 8) do
            if (config and (USize(1) << op.usize())) != 0 then
              ops.push(op)
            end
          end
          Generators.seq_of[_ListAction, Array[_ListAction]](
            Generators.zip3[U8, USize, USize](
              Generators.one_of[U8](ops),
              Generators.usize(0, 99),
              Generators.usize(0, 99)),
            1,
            60)
            .map[(USize, Array[_ListAction])](
              {(actions: Array[_ListAction]): (USize, Array[_ListAction]) =>
                (config, actions)
              })
        })

  fun ref property(arg1: (USize, Array[_ListAction]), h: PropertyHelper) =>
    (let config, let actions) = arg1
    var l: List[USize] = Nil[USize]
    var model = Array[USize]

    for (i, action) in actions.pairs() do
      (let op, let a, let b) = action
      let n = model.size()
      match op
      | 0 =>
        l = l.prepend(a)
        model.unshift(a)
      | 1 =>
        l = l.reverse()
        model.reverse_in_place()
      | 2 =>
        l = l.map[USize]({(x) => x + 1 })
        let m = Array[USize](n)
        for x in model.values() do m.push(x + 1) end
        model = m
      | 3 =>
        let keep = b % 10
        l = l.filter({(x)(keep) => x >= keep })
        let m = Array[USize](n)
        for x in model.values() do if x >= keep then m.push(x) end end
        model = m
      | 4 =>
        let k = a % (n + 1)
        l = l.drop(k)
        model = model.slice(k)
      | 5 =>
        let k = a % (n + 1)
        l = l.take(k)
        model = model.slice(0, k)
      | 6 =>
        // a short list, so a run of concats grows the list by a constant
        // rather than doubling it
        l = l.concat(Lists[USize]([a; b]))
        model = Array[USize](n + 2) .> append(model) .> push(a) .> push(b)
      | 7 =>
        // doubling, so it is only drawn while the list is short enough that a
        // run of them stays bounded
        if n <= 200 then
          l = l.flat_map[USize]({(x) => Lists[USize]([x; x]) })
          let m = Array[USize](n * 2)
          for x in model.values() do m .> push(x) .> push(x) end
          model = m
        end
      end

      let after: String val =
        " after action " + i.string() + " (op " + op.string() + ", " +
          a.string() + ", " + b.string() + "), config " + config.string()
      h.assert_eq[USize](model.size(), l.size(), "size" + after)
      h.assert_array_eq[USize](
        model, _ListCheck.contents(l), "contents" + after)
    end

class \nodoc\ iso _ListLawsProperty
  is Property[(Array[USize], Array[USize], USize)]
  """
  Laws that relate the operations to each other, each of which must hold for
  any list.

  A model property checks each operation against a hand written model, so an
  operation and its model can be wrong together. These check the operations
  against each other instead, which does not need a model to be right.
  """
  fun name(): String => "collections/persistent/List (property: laws)"

  fun gen(): Generator[(Array[USize], Array[USize], USize)] =>
    Generators.zip3[Array[USize], Array[USize], USize](
      _ListGen.contents(), _ListGen.contents(), Generators.usize(0, 99))

  fun ref property(
    arg1: (Array[USize], Array[USize], USize),
    h: PropertyHelper)
    ?
  =>
    (let xs, let ys, let k) = arg1
    let l = _ListGen.build(xs)
    let a = _ListGen.build(xs)
    let b = _ListGen.build(ys)
    let n = xs.size()
    let cut = k % (n + 1)
    let even = {(x: USize): Bool => (x % 2) == 0 }
    let odd = {(x: USize): Bool => (x % 2) != 0 }

    h.assert_array_eq[USize](
      xs, _ListCheck.contents(l.reverse().reverse()), "reverse . reverse")

    h.assert_array_eq[USize](
      xs,
      _ListCheck.contents(l.take(cut).concat(l.drop(cut))),
      "take . concat . drop")

    h.assert_array_eq[USize](
      xs,
      _ListCheck.contents(
        l.take_while(even).concat(l.drop_while(even))),
      "take_while . concat . drop_while")

    (let hits, let misses) = l.partition(even)
    h.assert_array_eq[USize](
      _ListCheck.contents(l.filter(even)),
      _ListCheck.contents(hits),
      "partition agrees with filter")
    h.assert_array_eq[USize](
      _ListCheck.contents(l.filter(odd)),
      _ListCheck.contents(misses),
      "partition agrees with the complementary filter")

    // reversing a concatenation swaps the operands
    h.assert_array_eq[USize](
      _ListCheck.contents(a.concat(b).reverse()),
      _ListCheck.contents(b.reverse().concat(a.reverse())),
      "reverse distributes over concat")

    h.assert_eq[USize](
      xs.size() + ys.size(), a.concat(b).size(), "concat adds the sizes")

    // mapping twice is mapping the composition once
    h.assert_array_eq[USize](
      _ListCheck.contents(
        l.map[USize]({(x) => x + 1 }).map[USize]({(x) => x * 2 })),
      _ListCheck.contents(l.map[USize]({(x) => (x + 1) * 2 })),
      "map composes")

    // flat_map with a single element list is map
    h.assert_array_eq[USize](
      xs,
      _ListCheck.contents(l.flat_map[USize]({(x) => Lists[USize]([x]) })),
      "flat_map of a singleton is the identity")

    // folding with prepend rebuilds the list backwards
    h.assert_array_eq[USize](
      _ListCheck.contents(l.reverse()),
      _ListCheck.contents(
        l.fold[List[USize]](
          {(acc, x) => acc.prepend(x) }, Lists[USize].empty())),
      "fold with prepend is reverse")

    h.assert_eq[Bool](
      l.every(even), not l.exists(odd), "every is not exists of the negation")

    h.assert_true(
      Lists[USize].eq[USize](l, _ListGen.build(xs))?, "eq of equal lists")

    // `Lists.from` is the one constructor the generators avoid, so nothing
    // else here would see it reorder. It returned its elements backwards
    // once, which is what 8144dceb0 fixed.
    h.assert_array_eq[USize](
      xs, _ListCheck.contents(Lists[USize].from(xs.values())), "Lists.from")
    h.assert_array_eq[USize](
      xs, _ListCheck.contents(Lists[USize](xs)), "Lists.apply")

class \nodoc\ iso _ListIteratorsProperty is Property[Array[USize]]
  """
  `values()` agrees with reading the list through `head` and `tail`, keeps the
  `Iterator` contract, and leaves the list it came from alone.

  The iterator is driven through `has_next` and `next` rather than a `for`
  loop. A `for` loop turns an error from `next` into a `break`, so it reports
  a truncated iteration as a complete one, which is how the same defect
  shipped in the map iterators.
  """
  fun name(): String => "collections/persistent/List (property: iterators)"

  fun gen(): Generator[Array[USize]] => _ListGen.contents()

  fun ref property(arg1: Array[USize], h: PropertyHelper) =>
    let l = _ListGen.build(arg1)

    (let drained, let broke) = _ListCheck.drain(l)
    h.assert_false(broke, "iterator contract")
    h.assert_array_eq[USize](arg1, drained, "values")

    // an exhausted iterator stays exhausted, and does not yield again
    let it = l.values()
    while it.has_next() do
      try it.next()? else break end
    end
    h.assert_false(it.has_next(), "exhausted iterator reports exhausted")
    var raised = false
    try it.next()? else raised = true end
    h.assert_true(raised, "exhausted iterator raises")

    // two iterators over one list do not disturb each other
    (let first, let broke_first) = _ListCheck.drain(l)
    (let second, let broke_second) = _ListCheck.drain(l)
    h.assert_false(broke_first or broke_second, "two iterators, contract")
    h.assert_array_eq[USize](first, second, "two iterators agree")

    h.assert_array_eq[USize](
      arg1, _ListCheck.contents(l), "the list after iterating")

type _VecAction is (U8, USize, USize)
  """
  One generated operation: an operation tag and two arguments whose meaning
  depends on the tag.
  """

primitive \nodoc\ _VecGen
  fun sizes(): Generator[USize] =>
    """
    Sizes biased toward the points where the trie changes shape: at 32 the tail
    is flushed into the root, and at 64 and 1_056 the root gains a level.
    """
    Generators.frequency[USize](
      [ as WeightedGenerator[USize]:
        (5, Generators.usize(0, 70))
        (3, Generators.usize(0, 1_500))
        (2, Generators.one_of[USize](
          [as USize: 0; 1; 31; 32; 33; 63; 64; 65; 1_023; 1_055; 1_056; 1_057]))
      ])

  fun contents(): Generator[Array[USize]] =>
    """
    Elements are drawn from a small range so that repeats are common, which is
    what `find` and `contains` need to be interesting.
    """
    sizes().flat_map[Array[USize]](
      {(n: USize): Generator[Array[USize]] =>
        Generators.seq_of[USize, Array[USize]](Generators.usize(0, 99), n, n)})

  fun configured_actions(max_actions: USize)
    : Generator[(USize, Array[_VecAction])]
  =>
    """
    A random subset of the operations, paired with a sequence drawing only
    from that subset.

    A sequence drawing from every operation walks a size in the high hundreds
    and usually adds a level to the root; withholding `pop`, `delete` and
    `remove` from some samples is what drives the vector deeper still.

    The operations are numbered 0 push, 1 pop, 2 update, 3 insert, 4 delete,
    5 remove, 6 a batch of additions. `config` is the bitmask of the ones a
    sample enabled. Both numbers appear in a failure message and are not
    otherwise decodable.
    """
    Generators.usize(0, 127)
      .flat_map[(USize, Array[_VecAction])](
        {(bits: USize)(max_actions): Generator[(USize, Array[_VecAction])] =>
          // `push` is always enabled; with no way to add elements a sample
          // exercises nothing
          let config = bits or 1
          let ops = Array[U8]
          for op in _Range[U8].till(0, 7) do
            if (config and (USize(1) << op.usize())) != 0 then
              ops.push(op)
            end
          end
          Generators.seq_of[_VecAction, Array[_VecAction]](
            Generators.zip3[U8, USize, USize](
              Generators.one_of[U8](ops),
              Generators.usize(0, 1_000),
              Generators.usize(0, 1_000)),
            1,
            max_actions)
            .map[(USize, Array[_VecAction])](
              {(actions: Array[_VecAction]): (USize, Array[_VecAction]) =>
                (config, actions)
              })
        })

  fun build(elements: ReadSeq[USize]): Vec[USize] =>
    var v = Vec[USize]
    for x in elements.values() do v = v.push(x) end
    v

primitive \nodoc\ _VecCheck
  fun contents(v: Vec[USize]): Array[USize] =>
    """
    Read a vector out through `apply`, which the example based tests cover, so
    that the iterators can be checked against it rather than against
    themselves.
    """
    let out = Array[USize](v.size())
    try
      for i in _Range[USize].till(0, v.size()) do out.push(v(i)?) end
    end
    out

class \nodoc\ iso _VecModelProperty is Property[(USize, Array[_VecAction])]
  """
  Apply a generated sequence of operations to a `Vec` and to an `Array` used as
  a model, then check that the two hold the same elements.

  Each sample enables a random subset of the operations; see
  `_VecGen.configured_actions` for how the subset and the sequence are drawn.
  """
  fun name(): String => "collections/persistent/Vec (property: model)"

  fun gen(): Generator[(USize, Array[_VecAction])] =>
    _VecGen.configured_actions(100)

  fun ref property(arg1: (USize, Array[_VecAction]), h: PropertyHelper) ? =>
    (let config, let actions) = arg1
    var v = Vec[USize]
    let model = Array[USize]

    for (op, a, b) in actions.values() do
      let n = model.size()
      match op
      | 0 =>
        v = v.push(a)
        model.push(a)
      | 1 =>
        if n > 0 then
          v = v.pop()?
          model.pop()?
        end
      | 2 =>
        if n > 0 then
          let i = a % n
          v = v.update(i, b)?
          model.update(i, b)?
        end
      | 3 =>
        if n > 0 then
          let i = a % n
          v = v.insert(i, b)?
          model.insert(i, b)?
        end
      | 4 =>
        if n > 0 then
          let i = a % n
          v = v.delete(i)?
          model.delete(i)?
        end
      | 5 =>
        if n > 0 then
          let i = a % n
          // drawn from the whole size, so a count that runs past the end is
          // generated as readily as one that fits. `Array.remove` saturates,
          // so the model already carries the answer `Vec.remove` must give.
          let count = 1 + (b % n)
          v = v.remove(i, count)?
          model.remove(i, count)
        end
      | 6 =>
        // batches large enough that a sequence of them carries the vector past
        // 1_056 elements, where the root gains its second level
        let count = b % 300
        let added = Array[USize](count)
        for j in _Range[USize].till(0, count) do added.push(a + j) end
        v = v.concat(added.values())
        model.append(added)
      end
    end

    h.assert_eq[USize](
      model.size(), v.size(), "size, config " + config.string())
    h.assert_array_eq[USize](
      model, _VecCheck.contents(v), "contents, config " + config.string())

class \nodoc\ iso _VecLawsProperty is Property[(Array[USize], USize, USize)]
  """
  Laws that relate the operations to each other, each of which must hold for
  any vector.
  """
  fun name(): String => "collections/persistent/Vec (property: laws)"

  fun gen(): Generator[(Array[USize], USize, USize)] =>
    Generators.zip3[Array[USize], USize, USize](
      _VecGen.contents(), Generators.usize(0, 1_000), Generators.usize(0, 99))

  fun ref property(arg1: (Array[USize], USize, USize), h: PropertyHelper) ? =>
    (let elements, let idx, let value) = arg1
    let v = _VecGen.build(elements)
    let n = elements.size()

    // reverse maps index i to n - 1 - i
    let backwards = Array[USize](n)
    for i in _Range[USize].till(0, n) do
      backwards.push(elements((n - 1) - i)?)
    end
    h.assert_array_eq[USize](
      backwards, _VecCheck.contents(v.reverse()), "reverse")

    // reversing twice is the identity
    h.assert_array_eq[USize](
      elements, _VecCheck.contents(v.reverse().reverse()), "reverse . reverse")

    // pushing then popping is the identity
    h.assert_array_eq[USize](
      elements, _VecCheck.contents(v.push(value).pop()?), "push . pop")

    // inserting then deleting at the same index is the identity
    if n > 0 then
      let i = idx % n
      h.assert_array_eq[USize](
        elements,
        _VecCheck.contents(v.insert(i, value)?.delete(i)?),
        "insert . delete")
    end

    // splitting anywhere and rejoining is the identity
    let k = idx % (n + 1)
    h.assert_array_eq[USize](
      elements,
      _VecCheck.contents(v.slice(0, k).concat(v.slice(k).values())),
      "slice . concat")

class \nodoc\ iso _VecIteratorsProperty is Property[Array[USize]]
  """
  The three iterators agree with `apply`, with each other, and leave the vector
  they were created from alone.
  """
  fun name(): String => "collections/persistent/Vec (property: iterators)"

  fun gen(): Generator[Array[USize]] => _VecGen.contents()

  fun ref property(arg1: Array[USize], h: PropertyHelper) =>
    let n = arg1.size()
    let v = _VecGen.build(arg1)

    let indices = Array[USize](n)
    for i in _Range[USize].till(0, n) do indices.push(i) end

    let seen_values = Array[USize](n)
    for x in v.values() do seen_values.push(x) end
    h.assert_array_eq[USize](arg1, seen_values, "values")

    let seen_keys = Array[USize](n)
    for i in v.keys() do seen_keys.push(i) end
    h.assert_array_eq[USize](indices, seen_keys, "keys")

    let paired_keys = Array[USize](n)
    let paired_values = Array[USize](n)
    for (i, x) in v.pairs() do
      paired_keys.push(i)
      paired_values.push(x)
    end
    h.assert_array_eq[USize](indices, paired_keys, "pairs indices")
    h.assert_array_eq[USize](arg1, paired_values, "pairs values")

    // the iterators consume a copy of the leaf nodes, not the vector
    h.assert_array_eq[USize](
      arg1, _VecCheck.contents(v), "source after iteration")

class \nodoc\ iso _VecFindContainsProperty is Property[(Array[USize], USize)]
  """
  `find` and `contains` agree with a scan of the elements, including which
  appearance `nth` selects and where `offset` starts.
  """
  fun name(): String =>
    "collections/persistent/Vec (property: find and contains)"

  fun gen(): Generator[(Array[USize], USize)] =>
    _VecGen.contents().flat_map[(Array[USize], USize)](
      {(elements: Array[USize]): Generator[(Array[USize], USize)] =>
        // search for a value that is present as often as one that is not
        let probes = Array[USize](elements.size() + 1)
        probes.append(elements)
        probes.push(1_000)
        Generators.one_of[USize](probes)
          .map[(Array[USize], USize)](
            {(probe: USize): (Array[USize], USize) =>
              // the capture is seen as `box` from inside the lambda
              (elements.clone(), probe)})
      })

  fun ref property(arg1: (Array[USize], USize), h: PropertyHelper) ? =>
    (let elements, let probe) = arg1
    let v = _VecGen.build(elements)

    let hits = Array[USize]
    for (i, x) in elements.pairs() do
      if x == probe then hits.push(i) end
    end

    h.assert_eq[Bool](hits.size() > 0, v.contains(probe), "contains")

    // nth selects the nth appearance
    var found = Array[USize](hits.size())
    for k in _Range[USize].till(0, hits.size()) do
      found.push(try v.find(probe, 0, k)? else USize.max_value() end)
    end
    h.assert_array_eq[USize](hits, found, "find nth")

    // there is no appearance after the last one
    h.assert_error({() ? => v.find(probe, 0, hits.size())? }, "find past last")

    // offset starts the search
    if hits.size() > 0 then
      let last = hits(hits.size() - 1)?
      h.assert_eq[USize](last, v.find(probe, last)?, "find from offset")
      h.assert_error({() ? => v.find(probe, last + 1)? }, "find past offset")
    end

    // every element of the vector is found
    var missing = false
    for x in elements.values() do
      if not v.contains(x) then missing = true end
    end
    h.assert_false(missing, "contains every element")

primitive \nodoc\ _VecShape
  fun check(v: Vec[USize]): (USize, String) =>
    """
    Walk the trie and check the shape the vector code maintains. `Vec` holds
    its most recent elements in a tail array beside the root and flushes them
    into the trie as one leaf once 32 have gathered, so the trie holds whole
    leaves and the tail holds the remainder. Returns the number of elements
    in the trie, and the first invariant broken or an empty string when the
    shape is sound.

    The count comes from the trie's own arrays and never reads `size`, so a
    wrong `size` shows up as a disagreement. `_depth` drives the walk instead,
    so a wrong depth shows up as a leaf or a branch found where the other
    belongs, not as a count that differs. Neither `apply` nor the iterators
    are called, so a node an operation just rebuilt is read here for the first
    time, and a defect confined to those two is not visible here at all.

    Like `_MapShape`, this reports rather than asserts. A failure names the
    invariant that broke, and the slot path from the root when `_walk` was
    the one that found it; the caller names the operation.
    """
    let below = v._tail_offset()
    // `_tail_offset` subtracts the tail from the size, so a tail longer than
    // the vector shows up here as a wrapped count rather than a negative one
    if below > v.size() then
      return (0, "the tail is longer than the vector")
    end
    let tail = v.size() - below
    if tail > 32 then
      return (0, "tail holds " + tail.string() + ", over the 32 it flushes at")
    end

    match \exhaustive\ v._root_node()
    | None =>
      // -1 is the depth of a vector with no root. It is a `USize`, so the
      // value is `USize.max_value()`, and `_Bits.next_pow32` of it is 0.
      if v._root_depth() != -1 then
        return (0, "no root, but depth is " + v._root_depth().string())
      end
      if below != 0 then
        return (0, below.string() + " elements below the tail with no root")
      end
      (0, "")
    | let r: _VecNode[USize] =>
      if v._root_depth() == -1 then
        return (0, "a root at the empty vector's depth")
      end
      // a leaf is a flushed tail and `pop` takes a whole leaf back, so the
      // element count in the trie is always a multiple of 32
      if (below % 32) != 0 then
        return (0,
          below.string() + " below the tail, not a multiple of 32")
      end
      (let found, let broken) = _walk(r, v._root_depth(), "")
      if broken != "" then return (found, broken) end
      if found != below then
        return (found,
          "the trie holds " + found.string() + ", size gives " +
            below.string())
      end
      // an upper bound rather than an equality: `pop` lowers `_depth` only
      // from zero to -1, so a vector that grew and then shrank keeps the
      // depth it reached
      if below > _capacity(v._root_depth()) then
        return (found,
          "depth " + v._root_depth().string() + " cannot hold " +
            below.string())
      end
      (found, "")
    end

  fun _walk(node: _VecNode[USize], depth: USize, path: String val)
    : (USize, String)
  =>
    """
    `depth` counts up from zero at the leaves, the opposite of `_MapShape`'s,
    which counts down from zero at the root. `path` is the slot trail so far.
    """
    match \exhaustive\ node.entries()
    | let ls: Array[USize] val =>
      if depth != 0 then
        return (0, "a leaf above the bottom, at depth " + depth.string() + path)
      end
      // leaves are flushed tails, and `pop` takes a whole leaf back, so a
      // short leaf means an operation rebuilt one
      if ls.size() != 32 then
        return (0, "a leaf holding " + ls.size().string() + " of 32" + path)
      end
      (32, "")
    | let ns: _VecSubNodes[USize] val =>
      if depth == 0 then return (0, "a branch at the bottom" + path) end
      if ns.size() > 32 then
        return (0, "a branch with " + ns.size().string() + " children" + path)
      end

      var found: USize = 0
      var partial_seen = false
      for (i, child) in ns.pairs() do
        let here: String val = path + ", slot " + i.string()
        (let n, let broken) = _walk(child, depth - 1, here)
        if broken != "" then return (found + n, broken) end
        // elements fill left to right, so every child but the last is full.
        // A subtree emptied by `pop` is left in place rather than trimmed
        // above depth one, so trailing empty children are allowed; a
        // non-empty one after a child that is not full is not.
        if partial_seen and (n > 0) then
          return (found + n,
            "a non-empty child follows one that is not full" + here)
        end
        if n != _capacity(depth - 1) then partial_seen = true end
        found = found + n
      end
      (found, "")
    end

  fun _capacity(depth: USize): USize =>
    """
    Elements a full subtree at `depth` holds: 32 in a leaf, times 32 for each
    level above it. Multiplied out here rather than taken from
    `_Bits.next_pow32`, so an error in that function cannot reach both the
    code and the check and cancel out.
    """
    var cap: USize = 32
    for _ in _Range[USize].till(0, depth) do cap = cap * 32 end
    cap

class \nodoc\ iso _VecStructureProperty is Property[(USize, Array[_VecAction])]
  """
  The trie's shape after every operation, checked against the invariants the
  vector code maintains rather than against what a read returns.

  `_VecModelProperty` compares contents once the whole sequence has run, so a
  shape defect it catches surfaces as a wrong element at the end. This checks
  after each operation and names the operation that broke the shape and the
  invariant it broke.

  The check is on shape, not contents. No element value and no element
  position is read, so two full leaves swapped between slots pass it.
  `_VecModelProperty` stays the check on contents and order.

  Two things the trie does not guarantee are left unchecked: a subtree that
  `pop` empties above depth one, which stays in place, and a `_depth` that
  `pop` never lowers. Neither has been ruled a defect or a decision, so the
  check follows what `Vec` does today. Both loosen it, so a failure is never
  a false positive.
  """
  fun name(): String => "collections/persistent/Vec (property: structure)"

  fun gen(): Generator[(USize, Array[_VecAction])] =>
    _VecGen.configured_actions(60)

  fun ref property(arg1: (USize, Array[_VecAction]), h: PropertyHelper) ? =>
    (let config, let actions) = arg1
    var v = Vec[USize]
    var size: USize = 0

    for (i, action) in actions.pairs() do
      (let op, let a, let b) = action
      match op
      | 0 =>
        v = v.push(a)
        size = size + 1
      | 1 =>
        if size > 0 then
          v = v.pop()?
          size = size - 1
        end
      | 2 => if size > 0 then v = v.update(a % size, b)? end
      | 3 =>
        if size > 0 then
          v = v.insert(a % size, b)?
          size = size + 1
        end
      | 4 =>
        if size > 0 then
          v = v.delete(a % size)?
          size = size - 1
        end
      | 5 =>
        if size > 0 then
          let at = a % size
          let count = (1 + (b % size)).min(size - at)
          v = v.remove(at, count)?
          size = size - count
        end
      | 6 =>
        // batches large enough that a sequence of them carries the vector
        // past 1_056 elements, where the root gains its second level
        let count = b % 300
        for j in _Range[USize].till(0, count) do v = v.push(a + j) end
        size = size + count
      end

      let after: String val =
        " after action " + i.string() + " (op " + op.string() + ", " +
          a.string() + ", " + b.string() + "), config " + config.string()
      (let found, let broken) = _VecShape.check(v)
      h.assert_eq[String]("", broken, "shape" + after)
      h.assert_eq[USize](size, v.size(), "size" + after)
      let in_tail = v.size() - v._tail_offset()
      h.assert_eq[USize](size, found + in_tail, "elements" + after)
    end

type _TrieMap is HashMap[U64, U64, _TrieHash]

primitive \nodoc\ _TrieHash is mut.HashFunction[U64]
  """
  The low 32 bits of a key are its hash, so a test states where a key sits in
  the trie rather than assuming it. Bits 0 to 29 are the six 5-bit level
  indices, bits 30 and 31 select the collision bin, and bits 32 and up
  separate keys that share a hash.
  """
  fun hash(x: U64): USize => (x and 0xFFFF_FFFF).usize()
  fun eq(x: U64, y: U64): Bool => x == y

primitive \nodoc\ _TrieKey
  fun apply(levels: Array[U32] box, bin: U32 = 0, dup: U64 = 0): U64 =>
    """
    A key sitting at `levels`, one 5-bit index per depth counting from 0, in
    collision bin `bin`. Keys that differ only in `dup` have the same hash.
    """
    var h: U64 = 0
    for (d, i) in levels.pairs() do
      h = h or ((i and 0b11111).u64() << (d * 5).u64())
    end
    (h or ((bin and 0b11).u64() << 30)) or (dup << 32)

  fun build(keys: Array[U64] box): _TrieMap =>
    var m = _TrieMap
    for k in keys.values() do m = m.update(k, k) end
    m

class \nodoc\ iso _TestMapRemoveAbsentKey is UnitTest
  """
  Reaching a slot that holds a single entry means only that the key's hash
  indexes there. The entry may belong to a different key, so `remove` must
  compare before it deletes.

  The walk can stop on an entry at any depth, so both sides of the comparison
  are checked at every depth rather than only at the root.
  """
  fun name(): String => "collections/persistent/Map (remove absent key)"

  fun apply(h: TestHelper) ? =>
    for d in _Range[USize].till(0, 6) do
      let at: String val = " at depth " + d.string()

      // two keys sharing every level above `d` and differing at `d`, so the
      // levels above hold subnodes and `d` holds two bare entries
      let a_levels = _levels(d, 3)
      let b_levels = _levels(d, 7)
      let a = _TrieKey(a_levels)
      let b = _TrieKey(b_levels)
      let m = _TrieKey.build([a; b])
      h.assert_eq[USize](m.size(), 2, "built" + at)
      h.assert_eq[U64](m(a)?, a, "a present" + at)
      h.assert_eq[U64](m(b)?, b, "b present" + at)

      // an absent key whose walk stops on a's slot: below depth 5 it differs
      // one level further down, at depth 5 it has a's hash and a different key
      let absent =
        if d < 5 then
          let c_levels = _levels(d, 3)
          c_levels.push(9)
          _TrieKey(c_levels)
        else
          _TrieKey(a_levels, 0, 1)
        end
      h.assert_error({() ? => m.remove(absent)? }, "absent raises" + at)
      h.assert_eq[USize](m.size(), 2, "size after absent" + at)
      h.assert_eq[U64](m(a)?, a, "a survives absent" + at)
      h.assert_eq[U64](m(b)?, b, "b survives absent" + at)

      // the other side of the same comparison: a key that is there still goes
      let m2 = m.remove(a)?
      h.assert_eq[USize](m2.size(), 1, "size after present" + at)
      h.assert_false(m2.contains(a), "a gone" + at)
      h.assert_eq[U64](m2(b)?, b, "b survives present" + at)

      // sub returns a map instead of raising, so a caller sees no difference
      // between a no-op and a deletion
      let m3 = m - absent
      h.assert_eq[USize](m3.size(), 2, "sub size" + at)
      h.assert_eq[U64](m3(a)?, a, "sub keeps a" + at)
      h.assert_eq[U64](m3(b)?, b, "sub keeps b" + at)
    end

    // an absent key indexing to an empty slot must raise too, so the checks
    // above cannot be passing for the trivial reason
    let lone = _TrieKey([5])
    let m4 = _TrieKey.build([lone])
    h.assert_error({() ? => m4.remove(_TrieKey([6]))? }, "empty slot")
    h.assert_eq[USize](m4.size(), 1, "empty slot size")

    // removing from an empty map must raise rather than wrap `size` round
    let empty = _TrieMap
    h.assert_error({() ? => empty.remove(lone)? }, "empty map")
    h.assert_eq[USize](empty.size(), 0, "empty map size")
    h.assert_eq[USize]((empty - lone).size(), 0, "empty map sub size")

    // the collision layer compared keys already; this pins that it still does
    let c_a = _TrieKey([9], 0, 0)
    let c_b = _TrieKey([9], 0, 1)
    let m5 = _TrieKey.build([c_a; c_b])
    h.assert_error({() ? => m5.remove(_TrieKey([9], 0, 2))? }, "collision")
    h.assert_eq[USize](m5.size(), 2, "collision size")
    h.assert_eq[U64](m5(c_a)?, c_a, "collision keeps a")
    h.assert_eq[U64](m5(c_b)?, c_b, "collision keeps b")

    // Set removes through the same path, and `-` swallows the error, so the
    // set a caller gets back is the only evidence. Stated over a hash that
    // puts the absent element on a resident element's slot, which the default
    // hash would only do by chance.
    let s_a = _TrieKey([4])
    let s_b = _TrieKey([4; 6])
    let s = (HashSet[U64, _TrieHash] + s_a) + s_b
    h.assert_eq[USize](s.size(), 2, "set built")
    let s2 = s - _TrieKey([4; 2])
    h.assert_eq[USize](s2.size(), 2, "set size")
    h.assert_true(s2.contains(s_a), "set keeps a")
    h.assert_true(s2.contains(s_b), "set keeps b")

  fun _levels(depth: USize, last: U32): Array[U32] =>
    """
    Level indices that are 1 above `depth` and `last` at it, so two keys built
    with different `last` values split exactly at `depth`.
    """
    let levels = Array[U32](depth + 1)
    for _ in _Range[USize].till(0, depth) do levels.push(1) end
    levels.push(last)
    levels

class \nodoc\ iso _TestMapEmptyIteratorContract is UnitTest
  """
  `Iterator` requires `has_next` to be false once there is nothing left. A
  `for` loop cannot see a violation, because the sugar turns the error from
  `next` into a `break`, so this drives the protocol directly.
  """
  fun name(): String => "collections/persistent/Map (empty iterators)"

  fun apply(h: TestHelper) ? =>
    let fresh = Map[String, U32]
    h.assert_false(fresh.pairs().has_next(), "fresh pairs")
    h.assert_false(fresh.keys().has_next(), "fresh keys")
    h.assert_false(fresh.values().has_next(), "fresh values")
    h.assert_error({() ? => Map[String, U32].pairs().next()? }, "fresh next")

    // a map emptied by removal, which is the state a running program reaches
    let emptied = (Map[String, U32]("a") = 1).remove("a")?
    h.assert_eq[USize](emptied.size(), 0, "emptied size")
    h.assert_false(emptied.pairs().has_next(), "emptied pairs")
    h.assert_false(emptied.keys().has_next(), "emptied keys")
    h.assert_false(emptied.values().has_next(), "emptied values")

    h.assert_false(Set[String].values().has_next(), "set values")

    // one entry: has_next must be true exactly until the entry is taken
    let one = Map[String, U32]("a") = 1
    let p = one.pairs()
    h.assert_true(p.has_next(), "one before")
    h.assert_eq[String](p.next()?._1, "a", "one value")
    h.assert_false(p.has_next(), "one after")

class \nodoc\ val _MapAction is Stringable
  """
  One generated operation: an operation tag, a key seed and a value.

  A class rather than a tuple so that a failing sample prints the operations
  that produced it. An array of tuples is not `ReadSeq[Stringable]`, so
  the property test framework reports it as a digest, which
  for a map says nothing about which keys were involved.
  """
  let op: U8
  let seed: U64
  let value: U64

  new val create(op': U8, seed': U64, value': U64) =>
    op = op'
    seed = seed'
    value = value'

  fun string(): String =>
    "op" + op.string() + "/k" + _MapGen.key(seed).string() +
      "=" + value.string()

primitive \nodoc\ _MapGen
  fun key(seed: U64): U64 =>
    """
    A key that is zero at every level except one, so that two keys diverging
    at the same level branch there and keys diverging at different levels
    share the prefix above them. Drawing each level independently instead
    leaves depths three and below with a single child throughout, and the
    splits and compactions there are never reached.

    Keys differing only in the salt have one hash, which is what carries a
    pair down to the collision layer.
    """
    let depth = (seed and 0b111) % 6
    let index = (seed >> 3) and 0b11111
    let bin = (seed >> 8) and 0b11
    let salt = (seed >> 10) and 0b11
    ((index << (depth * 5)) or (bin << 30)) or (salt << 32)

  fun seeds(): Generator[U64] => Generators.u64(0, 16_383)

  fun actions(op_gen: Generator[U8]): Generator[_MapAction] =>
    Generators.zip3[U8, U64, U64](op_gen, seeds(), Generators.u64(0, 1_000))
      .map[_MapAction](
        {(t: (U8, U64, U64)): _MapAction =>
          _MapAction(t._1, t._2, t._3)
        })

  fun nth_key(model: mut.Map[U64, U64] box, n: USize): U64 ? =>
    """
    A key the model holds, so that an operation on a present key does not have
    to guess one.
    """
    var i: USize = 0
    for k in model.keys() do
      if i == n then return k end
      i = i + 1
    end
    error

primitive \nodoc\ _MapCheck
  fun drain(m: _TrieMap): (Array[(U64, U64)], Bool) =>
    """
    Drain an iterator through `has_next` and `next` rather than a `for` loop.
    The `for` sugar turns an error from `next` into a `break`, so a `for` loop
    cannot tell an exhausted iterator from one that raised.

    The returned flag is true when `next` raised while `has_next` was still
    true, or when `has_next` stayed true past the number of pairs the map
    holds. Both are the same contract violation, and swallowing either would
    leave this unable to fail.
    """
    let out = Array[(U64, U64)](m.size())
    let it = m.pairs()
    let limit = m.size() + 2
    while it.has_next() do
      if out.size() >= limit then return (out, true) end
      try out.push(it.next()?) else return (out, true) end
    end
    (out, false)

class \nodoc\ iso _MapModelProperty is Property[(USize, Array[_MapAction])]
  """
  Apply a generated sequence of operations to a persistent map and to a
  mutable map used as a model, then check that the two hold the same pairs.

  Each sample enables a random subset of the operations. A sequence drawing
  from every operation random walks around a small size; withholding the
  removals is what drives the trie deep enough to reach the collision layer.
  """
  fun name(): String => "collections/persistent/Map (property: model)"

  fun gen(): Generator[(USize, Array[_MapAction])] =>
    Generators.usize(0, 255)
      .flat_map[(USize, Array[_MapAction])](
        {(bits: USize): Generator[(USize, Array[_MapAction])] =>
          // insert is always enabled; with no way to add pairs a sample
          // exercises nothing
          let config = bits or 1
          let ops = Array[U8]
          for op in _Range[U8].till(0, 8) do
            if (config and (USize(1) << op.usize())) != 0 then
              ops.push(op)
            end
          end
          Generators.seq_of[_MapAction, Array[_MapAction]](
            _MapGen.actions(Generators.one_of[U8](ops)), 1, 60)
            .map[(USize, Array[_MapAction])](
              {(actions: Array[_MapAction]): (USize, Array[_MapAction]) =>
                (config, actions)
              })
        })

  fun ref property(arg1: (USize, Array[_MapAction]), h: PropertyHelper) ? =>
    (let config, let actions) = arg1
    let msg: String val = ", config " + config.string()
    var m = _TrieMap
    let model = mut.Map[U64, U64]

    for action in actions.values() do
      let op = action.op
      let v = action.value
      let k = _MapGen.key(action.seed)
      let n = model.size()
      match op
      | 0 =>
        m = m.update(k, v)
        model(k) = v
      | 1 =>
        if n > 0 then
          let k' = _MapGen.nth_key(model, v.usize() % n)?
          m = m.update(k', v)
          model(k') = v
        end
      | 2 =>
        if n > 0 then
          let k' = _MapGen.nth_key(model, v.usize() % n)?
          m = m.remove(k')?
          model.remove(k')?
        end
      | 3 =>
        // an absent key that walks to a resident key's slot: the same hash
        // bits below 32, a different key. Built by flipping a bit above the
        // hash, so it reaches that key's slot at whatever depth it sits. A
        // uniformly drawn key lands on an occupied slot only by chance.
        if n > 0 then
          let resident = _MapGen.nth_key(model, v.usize() % n)?
          let absent = resident xor (U64(1) << 32)
          if not model.contains(absent) then
            let before = m
            h.assert_error(
              {() ? => before.remove(absent)? },
              "remove absent" + msg)
            h.assert_eq[USize](m.size(), n, "remove absent size" + msg)
            h.assert_eq[U64](
              m(resident)?, model(resident)?, "remove absent victim" + msg)
          end
        end
      | 4 =>
        if n > 0 then
          let k' = _MapGen.nth_key(model, v.usize() % n)?
          m = m - k'
          model.remove(k')?
        end
      | 5 =>
        if n > 0 then
          let resident = _MapGen.nth_key(model, v.usize() % n)?
          let absent = resident xor (U64(1) << 32)
          if not model.contains(absent) then
            m = m - absent
            h.assert_eq[USize](m.size(), n, "sub absent size" + msg)
            h.assert_eq[U64](
              m(resident)?, model(resident)?, "sub absent victim" + msg)
          end
        end
      | 6 =>
        let batch = Array[(U64, U64)]
        for j in _Range[U64].till(0, 1 + (v % 8)) do
          let k' = _MapGen.key(action.seed + j)
          batch.push((k', v + j))
          model(k') = v + j
        end
        m = m.concat(batch.values())
      | 7 =>
        // the three lookups are three views of one operation and must agree
        if model.contains(k) then
          let want = model(k)?
          h.assert_eq[U64](m(k)?, want, "apply" + msg)
          h.assert_true(m.contains(k), "contains" + msg)
          h.assert_eq[U64](
            m.get_or_else(k, U64.max_value()), want, "get_or_else" + msg)
        else
          h.assert_false(m.contains(k), "contains absent" + msg)
          h.assert_eq[U64](
            m.get_or_else(k, U64.max_value()),
            U64.max_value(),
            "get_or_else absent" + msg)
        end
      end
    end

    // both directions: the map holds everything the model does, and nothing
    // the model does not. Checking one direction and a count passes even when
    // an entry has been silently dropped.
    h.assert_eq[USize](model.size(), m.size(), "size" + msg)
    for (k, v) in model.pairs() do
      h.assert_eq[U64](m(k)?, v, "model to map" + msg)
    end
    (let drained, let broke) = _MapCheck.drain(m)
    h.assert_false(broke, "iterator contract" + msg)
    h.assert_eq[USize](drained.size(), m.size(), "pairs count" + msg)
    let seen = mut.Set[U64]
    for (k, v) in drained.values() do
      h.assert_eq[U64](model(k)?, v, "map to model" + msg)
      h.assert_false(seen.contains(k), "duplicate key" + msg)
      seen.set(k)
    end

class \nodoc\ iso _MapIteratorsProperty is Property[Array[_MapAction]]
  """
  The three iterators agree with `apply`, agree with each other, and report
  exhaustion honestly. Driven through `has_next` and `next` directly, because
  the `for` sugar hides an iterator that raises instead of ending.
  """
  fun name(): String => "collections/persistent/Map (property: iterators)"

  fun gen(): Generator[Array[_MapAction]] =>
    Generators.seq_of[_MapAction, Array[_MapAction]](
      _MapGen.actions(Generators.one_of[U8]([as U8: 0; 1])), 0, 60)

  fun ref property(arg1: Array[_MapAction], h: PropertyHelper) ? =>
    var m = _TrieMap
    let model = mut.Map[U64, U64]

    for action in arg1.values() do
      let op = action.op
      let v = action.value
      let k = _MapGen.key(action.seed)
      match op
      | 0 =>
        m = m.update(k, v)
        model(k) = v
      | 1 =>
        if model.size() > 0 then
          let k' = _MapGen.nth_key(model, v.usize() % model.size())?
          m = m.remove(k')?
          model.remove(k')?
        end
      end
    end

    (let drained, let broke) = _MapCheck.drain(m)
    h.assert_false(broke, "pairs contract")
    h.assert_eq[USize](m.size(), drained.size(), "pairs count")

    // keys() and values() are separate classes with their own next()
    let ks = Array[U64](m.size())
    let kit = m.keys()
    while kit.has_next() do
      if ks.size() >= (m.size() + 2) then break end
      try ks.push(kit.next()?) else h.fail("keys contract"); break end
    end
    h.assert_eq[USize](m.size(), ks.size(), "keys count")

    let vs = Array[U64](m.size())
    let vit = m.values()
    while vit.has_next() do
      if vs.size() >= (m.size() + 2) then break end
      try vs.push(vit.next()?) else h.fail("values contract"); break end
    end
    h.assert_eq[USize](m.size(), vs.size(), "values count")

    let pair_keys = Array[U64](drained.size())
    let pair_values = Array[U64](drained.size())
    for (k, v) in drained.values() do
      pair_keys.push(k)
      pair_values.push(v)
    end
    h.assert_array_eq_unordered[U64](pair_keys, ks, "keys agree with pairs")
    h.assert_array_eq_unordered[U64](pair_values, vs, "values agree with pairs")

    // the keys the iterator yields are compared against the model rather than
    // against another iterator, so the check is not circular
    let model_keys = Array[U64](model.size())
    for k in model.keys() do model_keys.push(k) end
    h.assert_array_eq_unordered[U64](
      model_keys, pair_keys, "keys agree with the model")

    // the map is unchanged by having been iterated
    h.assert_eq[USize](model.size(), m.size(), "size after iterating")
    for (k, v) in model.pairs() do
      h.assert_eq[U64](m(k)?, v, "value after iterating")
    end

class \nodoc\ iso _TestMapDefaultHash is UnitTest
  """
  Uses the default `String` hash over ordinary keys, which is the distribution
  a caller gets, and checks the map against a mutable one built from the same
  pairs.
  """
  fun name(): String => "collections/persistent/Map (default hash)"

  fun apply(h: TestHelper) ? =>
    let count: USize = 300
    var p = Map[String, U64]
    let model = mut.Map[String, U64]

    for i in _Range[USize].till(0, count) do
      let k: String val = "key" + i.string()
      let v = (i * 7919).u64()
      p = p(k) = v
      model(k) = v
      h.assert_eq[USize](model.size(), p.size(), "size while building")
    end

    for (k, v) in model.pairs() do
      h.assert_eq[U64](p(k)?, v, "model to map")
      h.assert_true(p.contains(k), "contains")
    end

    var seen: USize = 0
    let it = p.pairs()
    while it.has_next() do
      if seen > count then
        h.fail("pairs did not report exhaustion")
        break
      end
      (let k, let v) = it.next()?
      seen = seen + 1
      h.assert_eq[U64](model(k)?, v, "map to model")
    end
    h.assert_eq[USize](count, seen, "pairs count")

    // whatever the default hash does with these, none of them is in the map,
    // so none of them may change it
    for i in _Range[USize].till(0, count) do
      let absent: String val = "absent" + i.string()
      let before = p
      h.assert_error({() ? => before.remove(absent)? }, "absent " + i.string())
    end
    h.assert_eq[USize](count, p.size(), "size after absent removes")
    for (k, v) in model.pairs() do
      h.assert_eq[U64](p(k)?, v, "value after absent removes")
    end

    for k in model.keys() do
      p = p.remove(k)?
    end
    h.assert_eq[USize](0, p.size(), "drained size")
    h.assert_false(p.pairs().has_next(), "drained iterator")

primitive \nodoc\ _MapShape
  fun check(root: _MapSubNodes[U64, U64, _TrieHash]): (USize, String) =>
    """
    Walk the trie and check the shape the node code maintains. Returns the
    number of entries found, and the first invariant broken or an empty
    string when the shape is sound.

    Counting the entries here is independent of both `size`, which is a
    field, and `pairs`, which walks the same nodes an operation just rebuilt,
    so it disagrees with them when either is wrong.

    The walk reports rather than asserts, for two reasons. A failure carries
    the depth and slot it happened at, which an assertion per node cannot
    because every node reaches the same handful of checks from the same
    lines. And the caller asserts once per operation, so a broken shape names
    the operation that broke it instead of repeating itself for every node
    left in the trie.
    """
    try _walk(root, 0, 0, true)? else (0, "the walk raised") end

  fun _walk(
    node: _MapSubNodes[U64, U64, _TrieHash],
    depth: U32,
    path: U32,
    is_root: Bool)
    : (USize, String) ?
  =>
    """
    `path` is the hash bits every key below this node shares: the level
    indices from the root down to `depth`, each in its own five bits.
    """
    let at: String val =
      " at depth " + depth.string() + ", path " + path.string()

    if (node.data_map and node.node_map) != 0 then
      return (0, "bitmaps overlap" + at)
    end
    let counted = (node.data_map.popcount() + node.node_map.popcount()).usize()
    if counted != node.nodes.size() then
      return (0, "node count disagrees with the bitmaps" + at)
    end
    if depth > 5 then return (0, "subnode below depth five" + at) end

    if not is_root then
      // only the root may hold nothing: there is no parent to compact it
      // into. `MapPairs` relies on this to iterate without a guard per node.
      if node.nodes.size() == 0 then
        return (0, "empty node below the root" + at)
      end
      if (node.nodes.size() == 1) and (node.data_map != 0) then
        return (0, "a lone entry was left uncompacted" + at)
      end
    end

    var found: USize = 0
    for idx in _Range[U32].till(0, 32) do
      let c_idx = node.compressed_idx(idx)
      if c_idx != -1 then
        // the bits a key in this slot has from the root down to here
        let slot = path or (idx << (depth * 5))
        let in_slot: String val = at + ", slot " + idx.string()

        match \exhaustive\ node.nodes(c_idx.usize_unsafe())?
        | let e: _MapEntry[U64, U64, _TrieHash] val =>
          // an entry reached by walking to this slot must be one the walk
          // for its own key would reach. Compaction lifts entries between
          // slots, and a lift to the wrong one leaves every count and
          // bitmap intact.
          let mask = (U32(1) << ((depth + 1) * 5)) - 1
          if (_TrieHash.hash(e.key).u32() and mask) != slot then
            return (found, "entry off its hash path" + in_slot)
          end
          found = found + 1
        | let sn: _MapSubNodes[U64, U64, _TrieHash] val =>
          (let n, let err) = _walk(sn, depth + 1, slot, false)?
          found = found + n
          if err != "" then return (found, err) end
        | let cs: _MapCollisions[U64, U64, _TrieHash] val =>
          if depth != 5 then
            return (found, "collisions node above depth five" + in_slot)
          end
          var n: USize = 0
          for (b, bin) in cs.bins.pairs() do
            for e in bin.values() do
              let hash = _TrieHash.hash(e.key).u32()
              // depths zero to five take bits 0 to 29; the bin is 30 and 31
              if (hash and 0x3FFF_FFFF) != slot then
                return (found + n, "collision entry off its path" + in_slot)
              end
              if _Bits.mask32(hash, _Bits.collision_depth()) != b.u32() then
                return (found + n, "collision entry in the wrong bin" + in_slot)
              end
              n = n + 1
            end
          end
          found = found + n
          if n < 2 then
            return (found, "collisions node holding one entry" + in_slot)
          end
        end
      end
    end
    (found, "")

class \nodoc\ iso _MapStructureProperty is Property[Array[_MapAction]]
  """
  The trie's shape after every operation, checked against the invariants the
  node code maintains rather than against what a lookup returns.
  """
  fun name(): String => "collections/persistent/Map (property: structure)"

  fun gen(): Generator[Array[_MapAction]] =>
    Generators.seq_of[_MapAction, Array[_MapAction]](
      _MapGen.actions(Generators.one_of[U8]([as U8: 0; 1; 2])), 0, 60)

  fun ref property(arg1: Array[_MapAction], h: PropertyHelper) ? =>
    var m = _TrieMap
    let model = mut.Map[U64, U64]

    for (i, action) in arg1.pairs() do
      let k = _MapGen.key(action.seed)
      let n = model.size()
      match action.op
      | 0 | 2 =>
        m = m.update(k, action.value)
        model(k) = action.value
      | 1 =>
        if n > 0 then
          let k' = _MapGen.nth_key(model, action.value.usize() % n)?
          m = m.remove(k')?
          model.remove(k')?
        end
      end
      let after: String val =
        " after action " + i.string() + " " + action.string()
      (let leaves, let broken) = _MapShape.check(m._root_node())
      h.assert_eq[String]("", broken, "shape" + after)
      h.assert_eq[USize](m.size(), leaves, "leaf count" + after)
    end

class \nodoc\ iso _TestSetRemoveAbsent is UnitTest
  """
  `HashSet` has no `remove`, so `sub` is its only removal, and `sub` returns a
  set rather than raising. The set a caller gets back is the only evidence
  that anything went wrong.

  `without` and `op_xor` reach the same path without the caller removing
  anything at all. Both test membership against the receiver but subtract from
  an accumulator, so an argument that yields an element twice subtracts it
  twice, and the second subtraction asks the accumulator to drop an element it
  no longer holds. Reading the receiver is what makes the toggle in `op_xor`
  idempotent, so these depend on `sub` leaving a set alone when the element is
  not there.
  """
  fun name(): String => "collections/persistent/Set (remove absent)"

  fun apply(h: TestHelper) =>
    // a and b share the root slot, so a stray removal of one takes the other
    // and the loss is visible rather than a matter of chance
    let a = _TrieKey([4])
    let b = _TrieKey([4; 6])
    // walks to a's slot and stops on it, which is where a removal that does
    // not compare the element takes a with it
    let absent = _TrieKey([4; 0; 9])
    // stops on a slot holding nothing, so a removal has nothing to take
    let unrelated = _TrieKey([7])
    let s = (HashSet[U64, _TrieHash] + a) + b
    _expect(h, "built", s, [a; b])

    _expect(h, "sub absent", s - absent, [a; b])
    _expect(h, "sub unrelated", s - unrelated, [a; b])
    _expect(h, "sub present", s - a, [b])

    // an argument yielding the same element twice removes it twice
    _expect(h, "without duplicate", s.without([a; a].values()), [b])
    _expect(h, "xor duplicate present", s.op_xor([a; a].values()), [b])

    // the same duplicate on the adding side of the toggle: xor against the
    // elements of an argument, not against each yield of it
    _expect(
      h,
      "xor duplicate absent",
      s.op_xor([absent; absent].values()),
      [a; b; absent])

    // every operator also takes a bare Iterator, which is the arm that a set
    // operand never reaches
    _expect(h, "or iterator", s.op_or([absent].values()), [a; b; absent])
    _expect(h, "and iterator", s.op_and([a; absent].values()), [a])
    _expect(h, "without iterator", s.without([b].values()), [a])

    // and the receiver is unchanged by any of it
    _expect(h, "receiver", s, [a; b])

  fun _expect(
    h: TestHelper,
    msg: String,
    got: HashSet[U64, _TrieHash],
    want: Array[U64])
  =>
    h.assert_eq[USize](want.size(), got.size(), msg + ": size")
    for v in want.values() do
      h.assert_true(got.contains(v), msg + ": element missing")
    end
