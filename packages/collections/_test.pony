use "pony_test"
use "random"
use "time"

primitive \nodoc\ _ConstantHash is HashFunction[USize]
  fun hash(x: box->USize!): USize => 0
  fun eq(x: box->USize!, y: box->USize!): Bool => x == y

actor \nodoc\ Main is TestList
  new create(env: Env) => PonyTest(env, this)
  new make() => None

  fun tag tests(test: PonyTest) =>
    // Tests below function across all systems and are listed alphabetically
    test(_TestFlags)
    test(_TestFlagsMultiBit)
    test(_TestHashSetContains)
    test(_TestHashSetIntersect)
    test(_TestHashSetCollisionIntersect)
    test(_TestHeap)
    test(_TestList)
    test(_TestListMutableAnyElement)
    test(_TestListNode)
    test(_TestListNodeEmpty)
    test(_TestListNodeNoneItem)
    test(_TestListNodeNotAnyItem)
    test(_TestListsContains)
    test(_TestListsDrop)
    test(_TestListsEvery)
    test(_TestListsExists)
    test(_TestListsFilter)
    test(_TestListsFlatMap)
    test(_TestListsFold)
    test(_TestListsFrom)
    test(_TestListsMap)
    test(_TestListsPartition)
    test(_TestListsReverse)
    test(_TestListsLargeList)
    test(_TestListsRnodes)
    test(_TestListsRvalues)
    test(_TestListsTake)
    test(_TestListsTakeWhile)
    test(_TestMap)
    test(_TestMapInsertIfAbsent)
    test(_TestMapHashFunc)
    test(_TestMapRemove)
    test(_TestMapUpsert)
    test(_TestMapChurn)
    test(_TestMapBackwardShift)
    test(_TestMapRemoveReinsert)
    test(_TestMapIterateAfterRemove)
    test(_TestMapCollisionInsert)
    test(_TestMapCollisionRemove)
    test(_TestRange)
    test.property[(U8, U8, U8)](_TestRangeMonotonicity)
    test.property[(U8, U8, U8)](_TestRangeThroughGeTill)
    test(_TestRing)
    test(_TestSort)
    test(_TestSortDegenerate)

class \nodoc\ iso _TestList is UnitTest
  fun name(): String => "collections/List"

  fun apply(h: TestHelper) ? =>
    let a = List[U32]
    a .> push(0) .> push(1) .> push(2)

    let b: List[U32] ref = a.clone()
    h.assert_eq[USize](b.size(), 3)
    h.assert_eq[U32](b(0)?, 0)
    h.assert_eq[U32](b(1)?, 1)
    h.assert_eq[U32](b(2)?, 2)

    b.remove(1)?
    h.assert_eq[USize](b.size(), 2)
    h.assert_eq[U32](b(0)?, 0)
    h.assert_eq[U32](b(1)?, 2)

    b.append_list(a)
    h.assert_eq[USize](b.size(), 5)
    h.assert_eq[U32](b(0)?, 0)
    h.assert_eq[U32](b(1)?, 2)
    h.assert_eq[U32](b(2)?, 0)
    h.assert_eq[U32](b(3)?, 1)
    h.assert_eq[U32](b(4)?, 2)

class \nodoc\ iso _TestListsFrom is UnitTest
  fun name(): String => "collections/Lists/from()"

  fun apply(h: TestHelper) ? =>
    let a = List[U32].from([1; 3; 5; 7; 9])

    h.assert_eq[USize](a.size(), 5)
    h.assert_eq[U32](a(0)?, 1)
    h.assert_eq[U32](a(1)?, 3)
    h.assert_eq[U32](a(2)?, 5)
    h.assert_eq[U32](a(3)?, 7)
    h.assert_eq[U32](a(4)?, 9)

    let b = List[U32].from(Array[U32])
    h.assert_eq[USize](b.size(), 0)

    // The array keeps its elements, and its type can be one of several that the
    // list holds.
    let strings = ["x"; "y"]
    let c = List[(String | None)].from[String](strings)
    c.push(None)
    h.assert_eq[USize](3, c.size())
    h.assert_eq[String]("y", c(1)? as String)
    h.assert_array_eq[String](["x"; "y"], strings)

class \nodoc\ iso _TestMap is UnitTest
  fun name(): String => "collections/Map"

  fun apply(h: TestHelper) ? =>
    let a = Map[String, U32]
    h.assert_eq[USize](0, a.size())
    h.assert_eq[USize](8, a.space())
    (a("0") = 0) as None
    (a("1") = 1) as None
    (a("2") = 2) as None
    (a("3") = 3) as None
    (a("4") = 4) as None
    (a("5") = 5) as None
    (a("6") = 6) as None

    h.assert_true(
      a.contains("0"),
      "contains did not find expected element in HashMap")
    h.assert_false(
      a.contains("7"),
      "contains found unexpected element in HashMap")

    h.assert_eq[U32](1, (a("1") = 11) as U32)
    h.assert_eq[U32](11, (a("1") = 1) as U32)

    let b = Map[String, U32]
    h.assert_eq[U32](0, b.insert("0", 0))
    h.assert_eq[U32](1, b.insert("1", 1))
    h.assert_eq[U32](2, b.insert("2", 2))
    h.assert_eq[U32](3, b.insert("3", 3))
    h.assert_eq[U32](4, b.insert("4", 4))
    h.assert_eq[U32](5, b.insert("5", 5))
    h.assert_eq[U32](6, b.insert("6", 6))

    h.assert_eq[USize](7, a.size())
    h.assert_eq[USize](16, a.space())
    h.assert_eq[USize](7, b.size())
    h.assert_eq[USize](16, b.space())

    var pair_count: USize = 0
    for (k, v) in a.pairs() do
      h.assert_eq[U32](b(k)?, v)
      pair_count = pair_count + 1
    end
    h.assert_eq[USize](7, pair_count)

    let a_removed_pair = a.remove("1")?
    h.assert_eq[String]("1", a_removed_pair._1)
    h.assert_eq[U32](1, a_removed_pair._2)
    h.assert_eq[USize](6, a.size())
    h.assert_eq[USize](16, a.space())

    a.compact()
    h.assert_eq[USize](6, a.size())
    h.assert_eq[USize](8, a.space())
    h.assert_eq[U32](0, a("0")?)
    h.assert_eq[U32](2, a("2")?)

    b.clear()
    h.assert_eq[USize](0, b.size())
    h.assert_eq[USize](8, b.space())

    let c = Map[String, U32]
    c.insert_if_absent("a", 1)
    h.assert_eq[U32](1, c("a")?)
    c.insert_if_absent("a", 2)
    h.assert_eq[U32](1, c("a")?)
    h.assert_eq[U32](0, c.insert_if_absent("0", 0))
    h.assert_eq[U32](0, c.insert_if_absent("0", 1))

    let d = c - "a"
    h.assert_error({() ? => d("a")? })

    let e = d + ("a", 1)
    h.assert_eq[U32](1, e("a")?)

class \nodoc\ iso _TestMapInsertIfAbsent is UnitTest
  fun name(): String => "collections/Map.insert_if_absent"

  fun apply(h: TestHelper) =>
    let m = Map[U64, U64]
    var k: U64 = 0
    while k < 1000 do
      let got = m.insert_if_absent(k, k + 1_000_000)
      h.assert_eq[U64](
        k + 1_000_000,
        got,
        "insert_if_absent(" + k.string() + ") returned wrong value")
      k = k + 1
    end

    k = 0
    while k < 1000 do
      let got = m.insert_if_absent(k, k + 2_000_000)
      h.assert_eq[U64](
        k + 1_000_000,
        got,
        "insert_if_absent(" + k.string() + ") should return existing value")
      k = k + 1
    end

class \nodoc\ iso _TestMapRemove is UnitTest
  fun name(): String => "collections/Map.remove"

  fun apply(h: TestHelper) ? =>
    let x: Map[U32, String] = Map[U32,String]
    x(1) = "one"
    h.assert_eq[USize](x.size(), 1)
    x.remove(1)?
    h.assert_eq[USize](x.size(), 0)

    x(2) = "two"
    h.assert_eq[USize](x.size(), 1)
    x.remove(2)?
    h.assert_eq[USize](x.size(), 0)

    x(11) = "here"
    h.assert_eq[String](x(11)?, "here")

class \nodoc\ iso _TestMapUpsert is UnitTest
  fun name(): String => "collections/Map.upsert"

  fun apply(h: TestHelper) ? =>
    let x: Map[U32, U64] = Map[U32,U64]
    let f = {(x: U64, y: U64): U64 => x + y }
    x.upsert(1, 5, f)
    h.assert_eq[U64](5, x(1)?)
    x.upsert(1, 3, f)
    h.assert_eq[U64](8, x(1)?)
    x.upsert(1, 4, f)
    h.assert_eq[U64](12, x(1)?)
    x.upsert(1, 2, f)
    h.assert_eq[U64](14, x(1)?)
    x.upsert(1, 1, f)
    h.assert_eq[U64](15, x(1)?)

    let x2: Map[U32, String] = Map[U32,String]
    let g = {(x: String, y: String): String => x + ", " + y }
    x2.upsert(1, "1", g)
    h.assert_eq[String]("1", x2(1)?)
    x2.upsert(1, "2", g)
    h.assert_eq[String]("1, 2", x2(1)?)
    x2.upsert(1, "3", g)
    h.assert_eq[String]("1, 2, 3", x2(1)?)
    x2.upsert(1, "abc", g)
    h.assert_eq[String]("1, 2, 3, abc", x2(1)?)
    x2.upsert(1, "def", g)
    h.assert_eq[String]("1, 2, 3, abc, def", x2(1)?)

    // verify correct results when we trigger a resize
    let prealloc: USize = 6
    let expected_initial_size: USize = (prealloc * 4) / 3
    let x3: Map[U32, U64] = Map[U32,U64](prealloc)
    let f' = {(x: U64, y: U64): U64 => x + y }
    h.assert_eq[USize](expected_initial_size, x3.space())
    h.assert_eq[U64](1, x3.upsert(1, 1, f'))
    h.assert_eq[U64](1, x3.upsert(2, 1, f'))
    h.assert_eq[U64](1, x3.upsert(3, 1, f'))
    h.assert_eq[U64](1, x3.upsert(4, 1, f'))
    h.assert_eq[U64](1, x3.upsert(5, 1, f'))
    h.assert_eq[U64](1, x3.upsert(6, 1, f'))
    h.assert_eq[U64](1, x3.upsert(7, 1, f'))
    h.assert_eq[U64](2, x3.upsert(5, 1, f'))
    h.assert_ne[USize](expected_initial_size, x3.space())

    let x4: Map[I32, I64] = Map[I32,I64]
    let i = {(x: I64, y: I64): I64 => x - y }
    x4.upsert(2, 4, i)
    h.assert_eq[I64](4, x4(2)?)
    x4.upsert(2, 4, i)
    h.assert_eq[I64](0, x4(2)?)
    x4.upsert(2, 4, i)
    h.assert_eq[I64](-4, x4(2)?)

class \nodoc\ iso _TestMapHashFunc is UnitTest
  fun name(): String => "collections/Map.hashfunc"

  fun apply(h: TestHelper) =>
    let a1: Array[U8] = [65; 77; 83; 0; 0; 39; 15; 0; 6; 200; 28; 0; 0; 0; 107]
    let a2: Array[U8] = [65; 77; 83; 0; 0; 39; 15; 0; 6; 200; 28; 0; 0; 0; 173]
    let h1: USize = @ponyint_hash_block(a1.cpointer(), a1.size())
    let h2: USize = @ponyint_hash_block(a2.cpointer(), a2.size())

    ifdef ilp32 then
      // I cannot find agreement on easy-to-find reference implementations
      // of half siphash-2-4.  These are the numbers to expect after
      // fixing GitHub bug 2979.  See comments in fun.c for details.
      h.assert_eq[USize](h1, 2478478751)
      h.assert_eq[USize](h2, 2780506380)
    else
      // The expected values on the right are generated by two reference
      // implementations:
      // C via NetBSD's src/external/mit/expat/dist/lib/siphash.h
      // C++ via
      // https://github.com/bloomberg/bde/blob/master/groups/bsl/bslh/bslh_siphashalgorithm.cpp
      h.assert_eq[USize](h1, 13698363685738975395)
      h.assert_eq[USize](h2, 17028932028986796913)
    end

class \nodoc\ iso _TestMapChurn is UnitTest
  fun name(): String => "collections/Map.churn"

  fun apply(h: TestHelper) ? =>
    let live: USize = 1000
    let cycles: USize = 10000
    let m = Map[USize, USize]

    var k: USize = 0
    while k < live do
      m(k) = k
      k = k + 1
    end
    h.assert_eq[USize](live, m.size())

    var fresh: USize = 1_000_000
    var i: USize = 0
    while i < cycles do
      m(fresh) = fresh
      m.remove(fresh)?
      fresh = fresh + 1
      i = i + 1
    end

    h.assert_eq[USize](live, m.size())
    k = 0
    while k < live do
      h.assert_eq[USize](
        k,
        m(k)?,
        "key " + k.string() + " has wrong value after churn")
      k = k + 1
    end

    h.assert_false(m.contains(USize.max_value()))

class \nodoc\ iso _TestMapBackwardShift is UnitTest
  fun name(): String => "collections/Map.backward_shift"

  fun apply(h: TestHelper) ? =>
    let m = Map[USize, USize]

    var k: USize = 0
    while k < 100 do
      m(k) = k
      k = k + 1
    end

    k = 0
    while k < 100 do
      m.remove(k)?
      k = k + 2
    end

    k = 1
    while k < 100 do
      h.assert_eq[USize](
        k,
        m(k)?,
        "key " + k.string() + " has wrong value after removals")
      k = k + 2
    end

    h.assert_eq[USize](50, m.size())

    k = 0
    while k < 100 do
      h.assert_false(m.contains(k))
      k = k + 2
    end

class \nodoc\ iso _TestMapRemoveReinsert is UnitTest
  fun name(): String => "collections/Map.remove_reinsert"

  fun apply(h: TestHelper) ? =>
    let m = Map[USize, USize]
    m(1) = 10
    m(2) = 20
    m(3) = 30

    m.remove(2)?
    h.assert_eq[USize](2, m.size())
    h.assert_false(m.contains(2))
    h.assert_eq[USize](10, m(1)?)
    h.assert_eq[USize](30, m(3)?)

    m(2) = 200
    h.assert_eq[USize](3, m.size())
    h.assert_eq[USize](200, m(2)?)
    h.assert_eq[USize](10, m(1)?)
    h.assert_eq[USize](30, m(3)?)

class \nodoc\ iso _TestMapIterateAfterRemove is UnitTest
  fun name(): String => "collections/Map.iterate_after_remove"

  fun apply(h: TestHelper) ? =>
    let m = Map[USize, USize]

    var k: USize = 0
    while k < 50 do
      m(k) = k * 10
      k = k + 1
    end

    k = 0
    while k < 50 do
      m.remove(k)?
      k = k + 3
    end

    let remaining = Set[USize]
    for (mk, mv) in m.pairs() do
      h.assert_eq[USize](mk * 10, mv)
      remaining.set(mk)
    end

    h.assert_eq[USize](m.size(), remaining.size())

    k = 0
    while k < 50 do
      if (k % 3) == 0 then
        h.assert_false(remaining.contains(k))
      else
        h.assert_true(
          remaining.contains(k),
          "key " + k.string() + " missing from iteration")
      end
      k = k + 1
    end

class \nodoc\ iso _TestMapCollisionInsert is UnitTest
  fun name(): String => "collections/Map.collision_insert"

  fun apply(h: TestHelper) ? =>
    let m = HashMap[USize, USize, _ConstantHash]

    var k: USize = 0
    while k < 6 do
      m(k) = k * 10
      k = k + 1
    end

    h.assert_eq[USize](6, m.size())

    k = 0
    while k < 6 do
      h.assert_true(m.contains(k))
      h.assert_eq[USize](k * 10, m(k)?)
      k = k + 1
    end

    h.assert_false(m.contains(99))

    m(3) = 999
    h.assert_eq[USize](999, m(3)?)
    h.assert_eq[USize](6, m.size())

class \nodoc\ iso _TestMapCollisionRemove is UnitTest
  fun name(): String => "collections/Map.collision_remove"

  fun apply(h: TestHelper) ? =>
    let m = HashMap[USize, USize, _ConstantHash]

    var k: USize = 0
    while k < 6 do
      m(k) = k * 10
      k = k + 1
    end

    // Remove from the middle of the chain
    m.remove(2)?
    h.assert_eq[USize](5, m.size())
    h.assert_false(m.contains(2))
    h.assert_eq[USize](0, m(0)?)
    h.assert_eq[USize](10, m(1)?)
    h.assert_eq[USize](30, m(3)?)
    h.assert_eq[USize](40, m(4)?)
    h.assert_eq[USize](50, m(5)?)

    // Remove from the front of the chain
    m.remove(0)?
    h.assert_eq[USize](4, m.size())
    h.assert_false(m.contains(0))
    h.assert_eq[USize](10, m(1)?)
    h.assert_eq[USize](30, m(3)?)
    h.assert_eq[USize](40, m(4)?)
    h.assert_eq[USize](50, m(5)?)

    // Remove from the end of the chain
    m.remove(5)?
    h.assert_eq[USize](3, m.size())
    h.assert_false(m.contains(5))
    h.assert_eq[USize](10, m(1)?)
    h.assert_eq[USize](30, m(3)?)
    h.assert_eq[USize](40, m(4)?)

    // Remove all remaining
    m.remove(1)?
    m.remove(3)?
    m.remove(4)?
    h.assert_eq[USize](0, m.size())

class \nodoc\ iso _TestRing is UnitTest
  fun name(): String => "collections/RingBuffer"

  fun apply(h: TestHelper) ? =>
    let a = RingBuffer[U64](4)
    a .> push(0) .> push(1) .> push(2) .> push(3)

    h.assert_eq[U64](a(0)?, 0)
    h.assert_eq[U64](a(1)?, 1)
    h.assert_eq[U64](a(2)?, 2)
    h.assert_eq[U64](a(3)?, 3)

    a .> push(4) .> push(5)

    h.assert_error({() ? => a(0)? }, "Read ring 0")
    h.assert_error({() ? => a(1)? }, "Read ring 1")

    h.assert_eq[U64](a(2)?, 2)
    h.assert_eq[U64](a(3)?, 3)
    h.assert_eq[U64](a(4)?, 4)
    h.assert_eq[U64](a(5)?, 5)

    h.assert_error({() ? => a(6)? }, "Read ring 6")

class \nodoc\ iso _TestListsMap is UnitTest
  fun name(): String => "collections/Lists/map()"

  fun apply(h: TestHelper) ? =>
    let a = List[U32]
    a .> push(0) .> push(1) .> push(2)

    let f = {(a: U32): U32 => a * 2 }
    let c = a.map[U32](f)

    h.assert_eq[USize](c.size(), 3)
    h.assert_eq[U32](c(0)?, 0)
    h.assert_eq[U32](c(1)?, 2)
    h.assert_eq[U32](c(2)?, 4)

    let empty = List[U32]
    h.assert_eq[USize](empty.map[U32](f).size(), 0)

class \nodoc\ iso _TestListsFlatMap is UnitTest
  fun name(): String => "collections/Lists/flat_map()"

  fun apply(h: TestHelper) ? =>
    let a = List[U32]
    a .> push(0) .> push(1) .> push(2)

    let f = {(a: U32): List[U32] => List[U32] .> push(a) .> push(a * 2) }
    let c = a.flat_map[U32](f)

    h.assert_eq[USize](c.size(), 6)
    h.assert_eq[U32](c(0)?, 0)
    h.assert_eq[U32](c(1)?, 0)
    h.assert_eq[U32](c(2)?, 1)
    h.assert_eq[U32](c(3)?, 2)
    h.assert_eq[U32](c(4)?, 2)
    h.assert_eq[U32](c(5)?, 4)

    let empty = List[U32]
    h.assert_eq[USize](empty.flat_map[U32](f).size(), 0)

class \nodoc\ iso _TestListsFilter is UnitTest
  fun name(): String => "collections/Lists/filter()"

  fun apply(h: TestHelper) ? =>
    let a = List[U32]
    a .> push(0) .> push(1) .> push(2) .> push(3)

    let f = {(a: U32): Bool => a > 1 }
    let b = a.filter(f)

    h.assert_eq[USize](b.size(), 2)
    h.assert_eq[U32](b(0)?, 2)
    h.assert_eq[U32](b(1)?, 3)

    let empty = List[U32]
    h.assert_eq[USize](empty.filter(f).size(), 0)

class \nodoc\ iso _TestListsFold is UnitTest
  fun name(): String => "collections/Lists/fold()"

  fun apply(h: TestHelper) ? =>
    let a = List[U32]
    a .> push(0) .> push(1) .> push(2) .> push(3)

    let f = {(acc: U32, x: U32): U32 => acc + x }
    let value = a.fold[U32](f, 0)

    h.assert_eq[U32](value, 6)

    let g = {(acc: List[U32], x: U32): List[U32] => acc .> push(x * 2) }
    let res_list = a.fold[List[U32]](g, List[U32])

    h.assert_eq[USize](res_list.size(), 4)
    h.assert_eq[U32](res_list(0)?, 0)
    h.assert_eq[U32](res_list(1)?, 2)
    h.assert_eq[U32](res_list(2)?, 4)
    h.assert_eq[U32](res_list(3)?, 6)

    let empty = List[U32]
    h.assert_eq[U32](empty.fold[U32](f, 42), 42)

class \nodoc\ iso _TestListMutableAnyElement is UnitTest
  """
  A `List[Any ref]` returns its elements through `apply`, `values`, `update`,
  `shift` and `pop`.
  """
  fun name(): String => "collections/List (mutable Any element)"

  fun apply(h: TestHelper) ? =>
    let a: String ref = String .> append("a")
    let b: String ref = String .> append("b")
    let list = List[Any ref] .> push(a) .> push(b)

    h.assert_is[Any tag](a, list(0)?)
    let readable: List[Any ref] box = list
    h.assert_is[Any tag](b, readable(1)?)
    let seq: ReadSeq[Any ref] box = list
    h.assert_is[Any tag](a, seq(0)?)

    let expected: Array[Any tag] = [a; b]
    var i: USize = 0
    for v in list.values() do
      h.assert_is[Any tag](expected(i)?, v)
      i = i + 1
    end
    h.assert_eq[USize](2, i)
    i = 0
    for v in readable.values() do
      h.assert_is[Any tag](expected(i)?, v)
      i = i + 1
    end
    h.assert_eq[USize](2, i)

    h.assert_is[Any tag](a, list(0)? = b)
    h.assert_is[Any tag](b, list.shift()?)
    h.assert_is[Any tag](b, list.pop()?)
    h.assert_eq[USize](0, list.size())

class \nodoc\ iso _TestListNode is UnitTest
  """
  The type of the item can be an interface that `None` implements too, or an
  `iso`.
  """
  fun name(): String => "collections/ListNode"

  fun apply(h: TestHelper) ? =>
    let a: String ref = String .> append("a")
    let b: String ref = String .> append("b")
    let node = ListNode[Stringable ref](a)

    h.assert_is[Any tag](a, node()?)
    h.assert_is[Any tag](a, node()? = b)
    let readable: ListNode[Stringable ref] box = node
    h.assert_is[Any tag](b, readable()?)
    h.assert_is[Any tag](b, node.pop()?)
    h.assert_error({()? => node()? })
    try
      node.pop()?
      h.fail("pop gave an item twice")
    end

    let boxed = ListNode[Any box](a)
    h.assert_is[Any tag](a, boxed()?)
    h.assert_is[Any tag](a, boxed()? = b)
    h.assert_is[Any tag](b, boxed.pop()?)
    h.assert_error({()? => boxed()? })

    let opaque = ListNode[Any tag](a)
    h.assert_is[Any tag](a, opaque()?)
    h.assert_is[Any tag](a, opaque()? = b)
    h.assert_is[Any tag](b, opaque.pop()?)
    h.assert_error({()? => opaque()? })

    let unique: String iso = ListNode[String iso]("c".clone()).pop()?
    h.assert_eq[String]("c", consume unique)

class \nodoc\ iso _TestListNodeEmpty is UnitTest
  """
  `apply`, `pop` and `update` raise an error for a node without an item.
  `update` also stores the new item.
  """
  fun name(): String => "collections/ListNode.empty"

  fun apply(h: TestHelper) ? =>
    h.assert_error({()? => ListNode[U32].empty()()? })
    h.assert_error({()? => ListNode[U32].empty().pop()? })

    let node = ListNode[U32].empty()
    try
      node()? = 1
      h.fail("update gave an item that the node didn't have")
    end
    h.assert_eq[U32](1, node()?)
    h.assert_eq[U32](1, node.pop()?)

class \nodoc\ iso _TestListNodeNoneItem is UnitTest
  """
  A node with `None` as its item isn't an empty node.
  """
  fun name(): String => "collections/ListNode (None item)"

  fun apply(h: TestHelper) ? =>
    let node = ListNode[(U32 | None)](None)
    h.assert_is[(U32 | None)](None, node()?)
    h.assert_is[(U32 | None)](None, node()? = U32(1))
    h.assert_is[(U32 | None)](U32(1), node()? = None)
    h.assert_is[(U32 | None)](None, node.pop()?)
    h.assert_error({()? => node()? })
    try
      node.pop()?
      h.fail("pop gave an item twice")
    end

class \nodoc, nosupertype\ _NotAny
  """
  A type that isn't an `Any`.
  """

class \nodoc\ iso _TestListNodeNotAnyItem is UnitTest
  """
  The type of the item doesn't have to be an `Any`. It can also be the type
  that `_Slot` uses to keep such an item.
  """
  fun name(): String => "collections/ListNode (item that isn't an Any)"

  fun apply(h: TestHelper) ? =>
    let a: _NotAny ref = _NotAny
    let b: _NotAny ref = _NotAny
    let node = ListNode[_NotAny](a)
    h.assert_true(node()? is a)
    h.assert_true((node()? = b) is a)
    let readable: ListNode[_NotAny] box = node
    h.assert_true(readable()? is b)
    h.assert_true(node.pop()? is b)
    h.assert_error({()? => node()? })
    try
      node()? = a
      h.fail("update gave an item that the node didn't have")
    end
    h.assert_true(node.pop()? is a)

    let mixed = ListNode[(_NotAny | None)](None)
    h.assert_true(mixed()? is None)
    h.assert_true(mixed.pop()? is None)
    h.assert_error({()? => mixed()? })

    let kept = ListNode[((_NotAny, None) | None)](None)
    h.assert_true(kept()? is None)
    h.assert_true((kept()? = (a, None)) is None)
    h.assert_true((kept.pop()? as (_NotAny, None))._1 is a)
    h.assert_error({()? => kept()? })

    let unique: _NotAny iso =
      ListNode[_NotAny iso](recover _NotAny end).pop()?

    let list = List[_NotAny] .> push(a) .> push(b)
    h.assert_true(list.shift()? is a)
    h.assert_true(list.pop()? is b)

class \nodoc\ iso _TestListsEvery is UnitTest
  fun name(): String => "collections/Lists/every()"

  fun apply(h: TestHelper) =>
    let a = List[U32]
    a .> push(0) .> push(1) .> push(2) .> push(3)

    let f = {(x: U32): Bool => x < 4 }
    let g = {(x: U32): Bool => x < 3 }
    let z = {(x: U32): Bool => x < 0 }
    let less_than_4 = a.every(f)
    let less_than_3 = a.every(g)
    let less_than_0 = a.every(z)

    h.assert_eq[Bool](less_than_4, true)
    h.assert_eq[Bool](less_than_3, false)
    h.assert_eq[Bool](less_than_0, false)

    let b = List[U32]
    let empty = b.every(f)
    h.assert_eq[Bool](empty, true)

class \nodoc\ iso _TestListsExists is UnitTest
  fun name(): String => "collections/Lists/exists()"

  fun apply(h: TestHelper) =>
    let a = List[U32]
    a .> push(0) .> push(1) .> push(2) .> push(3)

    let f = {(x: U32): Bool => x > 2 }
    let g = {(x: U32): Bool => x >= 0 }
    let z = {(x: U32): Bool => x < 0 }
    let gt2 = a.exists(f)
    let gte0 = a.exists(g)
    let lt0 = a.exists(z)

    h.assert_eq[Bool](gt2, true)
    h.assert_eq[Bool](gte0, true)
    h.assert_eq[Bool](lt0, false)

    let b = List[U32]
    let empty = b.exists(f)
    h.assert_eq[Bool](empty, false)

class \nodoc\ iso _TestListsPartition is UnitTest
  fun name(): String => "collections/Lists/partition()"

  fun apply(h: TestHelper) ? =>
    let a = List[U32]
    a .> push(0) .> push(1) .> push(2) .> push(3)

    let is_even = {(x: U32): Bool => (x % 2) == 0 }
    (let evens, let odds) = a.partition(is_even)

    h.assert_eq[USize](evens.size(), 2)
    h.assert_eq[U32](evens(0)?, 0)
    h.assert_eq[U32](evens(1)?, 2)
    h.assert_eq[USize](odds.size(), 2)
    h.assert_eq[U32](odds(0)?, 1)
    h.assert_eq[U32](odds(1)?, 3)

    let b = List[U32]
    (let empty_evens, let empty_odds) = b.partition(is_even)

    h.assert_eq[USize](empty_evens.size(), 0)
    h.assert_eq[USize](empty_odds.size(), 0)

class \nodoc\ iso _TestListsDrop is UnitTest
  fun name(): String => "collections/Lists/drop()"

  fun apply(h: TestHelper) ? =>
    let a = List[U32]
    a .> push(0) .> push(1) .> push(2) .> push(3) .> push(4)

    let b = a.drop(2)
    let c = a.drop(4)
    let d = a.drop(5)
    let e = a.drop(6)

    h.assert_eq[USize](b.size(), 3)
    h.assert_eq[U32](b(0)?, 2)
    h.assert_eq[U32](b(2)?, 4)
    h.assert_eq[USize](c.size(), 1)
    h.assert_eq[U32](c(0)?, 4)
    h.assert_eq[USize](d.size(), 0)
    h.assert_eq[USize](e.size(), 0)

    let empty = List[U32]
    let l = empty.drop(3)
    h.assert_eq[USize](l.size(), 0)

class \nodoc\ iso _TestListsTake is UnitTest
  fun name(): String => "collections/Lists/take()"

  fun apply(h: TestHelper) ? =>
    let a = List[U32]
    a .> push(0) .> push(1) .> push(2) .> push(3) .> push(4)

    let b = a.take(2)
    let c = a.take(4)
    let d = a.take(5)
    let e = a.take(6)
    let m = a.take(0)

    h.assert_eq[USize](b.size(), 2)
    h.assert_eq[U32](b(0)?, 0)
    h.assert_eq[U32](b(1)?, 1)
    h.assert_eq[USize](c.size(), 4)
    h.assert_eq[U32](c(0)?, 0)
    h.assert_eq[U32](c(1)?, 1)
    h.assert_eq[U32](c(2)?, 2)
    h.assert_eq[U32](c(3)?, 3)
    h.assert_eq[USize](d.size(), 5)
    h.assert_eq[U32](d(0)?, 0)
    h.assert_eq[U32](d(1)?, 1)
    h.assert_eq[U32](d(2)?, 2)
    h.assert_eq[U32](d(3)?, 3)
    h.assert_eq[U32](d(4)?, 4)
    h.assert_eq[USize](e.size(), 5)
    h.assert_eq[U32](e(0)?, 0)
    h.assert_eq[U32](e(1)?, 1)
    h.assert_eq[U32](e(2)?, 2)
    h.assert_eq[U32](e(3)?, 3)
    h.assert_eq[U32](e(4)?, 4)
    h.assert_eq[USize](m.size(), 0)

    let empty = List[U32]
    let l = empty.take(3)
    h.assert_eq[USize](l.size(), 0)

class \nodoc\ iso _TestListsTakeWhile is UnitTest
  fun name(): String => "collections/Lists/take_while()"

  fun apply(h: TestHelper) ? =>
    let a = List[U32]
    a .> push(0) .> push(1) .> push(2) .> push(3) .> push(4)

    let f = {(x: U32): Bool => x < 5 }
    let g = {(x: U32): Bool => x < 4 }
    let y = {(x: U32): Bool => x < 1 }
    let z = {(x: U32): Bool => x < 0 }
    let b = a.take_while(f)
    let c = a.take_while(g)
    let d = a.take_while(y)
    let e = a.take_while(z)

    h.assert_eq[USize](b.size(), 5)
    h.assert_eq[U32](b(0)?, 0)
    h.assert_eq[U32](b(1)?, 1)
    h.assert_eq[U32](b(2)?, 2)
    h.assert_eq[U32](b(3)?, 3)
    h.assert_eq[U32](b(4)?, 4)
    h.assert_eq[USize](c.size(), 4)
    h.assert_eq[U32](c(0)?, 0)
    h.assert_eq[U32](c(1)?, 1)
    h.assert_eq[U32](c(2)?, 2)
    h.assert_eq[U32](c(3)?, 3)
    h.assert_eq[USize](d.size(), 1)
    h.assert_eq[U32](d(0)?, 0)
    h.assert_eq[USize](e.size(), 0)

    let empty = List[U32]
    let l = empty.take_while(g)
    h.assert_eq[USize](l.size(), 0)

class \nodoc\ iso _TestListsContains is UnitTest
  fun name(): String => "collections/Lists/contains()"

  fun apply(h: TestHelper) =>
    let a = List[U32]
    a .> push(0) .> push(1) .> push(2)

    h.assert_eq[Bool](a.contains(0), true)
    h.assert_eq[Bool](a.contains(1), true)
    h.assert_eq[Bool](a.contains(2), true)
    h.assert_eq[Bool](a.contains(3), false)

    let empty = List[U32]
    h.assert_eq[Bool](empty.contains(0), false)

class \nodoc\ iso _TestListsReverse is UnitTest
  fun name(): String => "collections/Lists/reverse()"

  fun apply(h: TestHelper) ? =>
    let a = List[U32]
    a .> push(0) .> push(1) .> push(2)

    let b = a.reverse()

    h.assert_eq[USize](a.size(), 3)
    h.assert_eq[U32](a(0)?, 0)
    h.assert_eq[U32](a(1)?, 1)
    h.assert_eq[U32](a(2)?, 2)

    h.assert_eq[USize](b.size(), 3)
    h.assert_eq[U32](b(0)?, 2)
    h.assert_eq[U32](b(1)?, 1)
    h.assert_eq[U32](b(2)?, 0)

    let empty = List[U32]
    h.assert_eq[USize](empty.reverse().size(), 0)

class \nodoc\ iso _TestListsLargeList is UnitTest
  """
  Exercises map, flat_map, filter, fold, every, exists, reverse, and contains
  on a 100k-element list. These methods were once recursive; without iterative
  implementations a debug build overflows the stack at this size.
  """
  fun name(): String => "collections/Lists/large_list"

  fun apply(h: TestHelper) =>
    let n: USize = 100_000
    let a = List[USize]
    var i: USize = 0
    while i < n do
      a.push(i)
      i = i + 1
    end

    h.assert_eq[USize](a.map[USize]({(x: USize): USize => x }).size(), n)
    h.assert_eq[USize](
      a.flat_map[USize]({(x: USize): List[USize] =>
        List[USize] .> push(x)
      }).size(), n)
    h.assert_eq[USize](
      a.filter({(x: USize): Bool => (x % 2) == 0 }).size(), n / 2)
    h.assert_eq[USize](
      a.fold[USize]({(acc: USize, x: USize): USize => acc + 1 }, 0), n)
    h.assert_eq[Bool](a.every({(x: USize): Bool => x < n }), true)
    h.assert_eq[Bool](a.exists({(x: USize): Bool => x == (n - 1) }), true)
    h.assert_eq[USize](a.reverse().size(), n)
    h.assert_eq[Bool](a.contains[USize](n - 1), true)

class \nodoc\ iso _TestListsRnodes is UnitTest
  fun name(): String => "collections/Lists/rnodes()"

  fun apply(h: TestHelper) ? =>
    let a = List[U32].from([1; 2; 3])
    let r = Array[U32]
    for node in a.rnodes() do r.push(node()?) end
    h.assert_eq[USize](r.size(), 3)
    h.assert_eq[U32](r(0)?, 3)
    h.assert_eq[U32](r(1)?, 2)
    h.assert_eq[U32](r(2)?, 1)

    let empty = List[U32]
    var count: USize = 0
    for _ in empty.rnodes() do count = count + 1 end
    h.assert_eq[USize](count, 0)

    let single = List[U32].from([42])
    let s = Array[U32]
    for node in single.rnodes() do s.push(node()?) end
    h.assert_eq[USize](s.size(), 1)
    h.assert_eq[U32](s(0)?, 42)

class \nodoc\ iso _TestListsRvalues is UnitTest
  fun name(): String => "collections/Lists/rvalues()"

  fun apply(h: TestHelper) ? =>
    let a = List[U32].from([1; 2; 3])
    let r = Array[U32]
    for v in a.rvalues() do r.push(v) end
    h.assert_eq[USize](r.size(), 3)
    h.assert_eq[U32](r(0)?, 3)
    h.assert_eq[U32](r(1)?, 2)
    h.assert_eq[U32](r(2)?, 1)

    let empty = List[U32]
    var count: USize = 0
    for _ in empty.rvalues() do count = count + 1 end
    h.assert_eq[USize](count, 0)

    let single = List[U32].from([42])
    let s = Array[U32]
    for v in single.rvalues() do s.push(v) end
    h.assert_eq[USize](s.size(), 1)
    h.assert_eq[U32](s(0)?, 42)

class \nodoc\ iso _TestHashSetContains is UnitTest
  fun name(): String => "collections/HashSet/contains()"

  fun apply(h: TestHelper) =>
    let a = Set[U32]
    a .> set(0) .> set(1)

    let not_found_fail = "contains did not find expected element in HashSet"
    let found_fail = "contains found unexpected element in HashSet"

    // Elements in set should be found
    h.assert_true(a.contains(0), not_found_fail)
    h.assert_true(a.contains(1), not_found_fail)

    // Elements not in set should not be found
    h.assert_false(a.contains(2), found_fail)

    // Unsetting an element should cause it to not be found
    a.unset(0)
    h.assert_false(a.contains(0), found_fail)

    // And resetting an element should cause it to be found again
    a.set(0)
    h.assert_true(a.contains(0), not_found_fail)

class \nodoc\ iso _TestHashSetIntersect is UnitTest
  fun name(): String => "collections/HashSet/intersect()"

  fun apply(h: TestHelper) =>
    let tests =
      [ as (Array[U32], Array[U32], Array[U32]):
        ([1; 2; 3; 4; 5; 6; 10; 60], [1; 7], [1])
        ([1; 2; 3], [3; 2], [2; 3])
        ([1; 2; 3], [], [])
        ([], [1; 2], [])
        ([], [], [])
        ([as U32: 1; 2; 3; 4; 5; 6; 7; 8; 9; 10; 11; 12],
          [3; 7; 11], [3; 7; 11])
      ]

    for test in tests.values() do
      let sa = Set[U32] .> union(test._1.values())
      let sb = Set[U32] .> union(test._2.values())
      let intersect = sa .> intersect(sb)
      h.assert_eq[USize](intersect.size(), test._3.size())
      for v in test._3.values() do
        h.assert_true(intersect.contains(v))
      end
    end

class \nodoc\ iso _TestHashSetCollisionIntersect is UnitTest
  fun name(): String => "collections/HashSet/collision_intersect()"

  fun apply(h: TestHelper) =>
    let sa = HashSet[USize, _ConstantHash]
    var k: USize = 0
    while k < 6 do
      sa.set(k)
      k = k + 1
    end

    let sb = HashSet[USize, _ConstantHash]
    sb.set(1)
    sb.set(3)
    sb.set(5)

    sa.intersect(sb)

    h.assert_eq[USize](3, sa.size())
    h.assert_true(sa.contains(1))
    h.assert_true(sa.contains(3))
    h.assert_true(sa.contains(5))
    h.assert_false(sa.contains(0))
    h.assert_false(sa.contains(2))
    h.assert_false(sa.contains(4))

class \nodoc\ iso _TestSort is UnitTest
  fun name(): String => "collections/Sort"

  fun apply(h: TestHelper) =>
    test_sort[USize](
      h,
      [23; 26; 31; 41; 53; 58; 59; 84; 93; 97],
      [31; 41; 59; 26; 53; 58; 97; 93; 23; 84])
    test_sort[I64](
      h,
      [-5467984; -784; 0; 0; 42; 59; 74; 238; 905; 959; 7586; 7586; 9845],
      [74; 59; 238; -784; 9845; 959; 905; 0; 0; 42; 7586; -5467984; 7586])
    test_sort[F64](
      h,
      [-959.7485; -784.0; 2.3; 7.8; 7.8; 59.0; 74.3; 238.2; 905; 9845.768],
      [74.3; 59.0; 238.2; -784.0; 2.3; 9845.768; -959.7485; 905; 7.8; 7.8])
    test_sort[String](
      h,
      [""; "%*&^*&^&"; "***"; "Hello"; "bar"; "f00"; "foo"; "foo"],
      [""; "Hello"; "foo"; "bar"; "foo"; "f00"; "%*&^*&^&"; "***"])
    test_sort[USize](h, [], [])
    test_sort[USize](h, [42], [42])

  fun test_sort[A: (Comparable[A] val & Stringable val)](
    h: TestHelper,
    sorted: Array[A],
    unsorted: Array[A])
  =>
    h.assert_array_eq[A](sorted, Sort[Array[A], A](unsorted))

class \nodoc\ iso _TestSortDegenerate is UnitTest
  """
  These inputs cause dual-pivot quicksort to degenerate to O(n) recursion
  depth. Without the heapsort fallback, they overflow the stack at moderate
  array sizes.
  """
  fun name(): String => "collections/Sort.degenerate"

  fun apply(h: TestHelper) =>
    let n: USize = 50_000

    let sorted = Array[USize](n)
    var i: USize = 0
    while i < n do
      sorted.push(i)
      i = i + 1
    end
    Sort[Array[USize], USize](sorted)
    _assert_sorted(h, sorted, n)

    let reversed = Array[USize](n)
    i = n
    while i > 0 do
      i = i - 1
      reversed.push(i)
    end
    Sort[Array[USize], USize](reversed)
    _assert_sorted(h, reversed, n)

    let equal = Array[USize](n)
    i = 0
    while i < n do
      equal.push(42)
      i = i + 1
    end
    Sort[Array[USize], USize](equal)
    _assert_sorted(h, equal, n)

  fun _assert_sorted(h: TestHelper, a: Array[USize], n: USize) =>
    h.assert_eq[USize](a.size(), n)
    try
      var i: USize = 1
      while i < n do
        if a(i - 1)? > a(i)? then
          h.fail("array not sorted at index " + i.string())
          return
        end
        i = i + 1
      end
    else
      h.fail("array access out of bounds during sort verification")
    end

class \nodoc\ iso _TestRange is UnitTest
  fun name(): String => "collections/Range"

  fun apply(h: TestHelper) ? =>
    // till — ascending
    _expect[USize](h, Range[USize].till(0, 5), [0; 1; 2; 3; 4])
    _expect[U8](h, Range[U8].till(0, 3), [0; 1; 2])
    _expect[I8](h, Range[I8].till(-2, 2), [-2; -1; 0; 1])
    _expect[ISize](h, Range[ISize].till(-10, -7), [-10; -9; -8])

    // till — descending
    _expect[USize](h, Range[USize].till(5, 0), [5; 4; 3; 2; 1])
    _expect[I8](h, Range[I8].till(2, -2), [2; 1; 0; -1])
    _expect[ISize](h, Range[ISize].till(1, -1), [1; 0])

    // through — ascending
    _expect[USize](h, Range[USize].through(0, 5), [0; 1; 2; 3; 4; 5])
    _expect[U8](h, Range[U8].through(0, 3), [0; 1; 2; 3])
    _expect[I8](h, Range[I8].through(-2, 2), [-2; -1; 0; 1; 2])

    // through — descending
    _expect[USize](h, Range[USize].through(5, 0), [5; 4; 3; 2; 1; 0])
    _expect[I32](h, Range[I32].through(2, -2), [2; 1; 0; -1; -2])
    _expect[ISize](h, Range[ISize].through(1, -1), [1; 0; -1])

    // step > 1
    _expect[USize](h, Range[USize].till(0, 10, 3), [0; 3; 6; 9])
    _expect[USize](h, Range[USize].through(0, 9, 3), [0; 3; 6; 9])
    _expect[I32](h, Range[I32].till(10, 0, 3), [10; 7; 4; 1])
    _expect[I32](h, Range[I32].through(9, 0, 3), [9; 6; 3; 0])
    _expect[USize](h, Range[USize].till(0, 10, 2), [0; 2; 4; 6; 8])
    _expect[USize](h, Range[USize].through(0, 10, 2), [0; 2; 4; 6; 8; 10])
    _expect[USize](h, Range[USize].till(0, 1, 2), [0])
    _expect[USize](h, Range[USize].through(0, 1, 2), [0])

    // single element via through(n, n)
    _expect[USize](h, Range[USize].through(5, 5), [5])
    _expect[I8](h, Range[I8].through(0, 0), [0])
    _expect[F64](h, Range[F64].through(1.0, 1.0), [1.0])

    // empty via till(n, n)
    _expect[USize](h, Range[USize].till(5, 5), Array[USize])
    _expect[I8](h, Range[I8].till(0, 0), Array[I8])

    // overflow safety — unsigned descending past zero
    _expect[U8](h, Range[U8].through(2, 0), [2; 1; 0])
    _expect[USize](h, Range[USize].through(2, 0), [2; 1; 0])

    // overflow safety — unsigned ascending near max
    _expect[U8](h, Range[U8].through(250, 255), [250; 251; 252; 253; 254; 255])

    // overflow safety — full range (must terminate, not loop forever)
    let full_asc = Array[U8] .> concat(Range[U8].through(0, 255))
    h.assert_eq[USize](full_asc.size(), 256)
    h.assert_eq[U8](full_asc(0)?, 0)
    h.assert_eq[U8](full_asc(255)?, 255)

    let full_desc = Array[U8] .> concat(Range[U8].through(255, 0))
    h.assert_eq[USize](full_desc.size(), 256)
    h.assert_eq[U8](full_desc(0)?, 255)
    h.assert_eq[U8](full_desc(255)?, 0)

    let full_i8 = Array[I8] .> concat(Range[I8].through(-128, 127))
    h.assert_eq[USize](full_i8.size(), 256)
    h.assert_eq[I8](full_i8(0)?, -128)
    h.assert_eq[I8](full_i8(255)?, 127)

    let full_i8_desc = Array[I8] .> concat(Range[I8].through(127, -128))
    h.assert_eq[USize](full_i8_desc.size(), 256)
    h.assert_eq[I8](full_i8_desc(0)?, 127)
    h.assert_eq[I8](full_i8_desc(255)?, -128)

    // overflow safety — step-induced wraparound
    let step_wrap = Array[U8] .> concat(Range[U8].till(0, 255, 2))
    h.assert_eq[USize](step_wrap.size(), 128)
    h.assert_eq[U8](step_wrap(0)?, 0)
    h.assert_eq[U8](step_wrap(127)?, 254)
    _expect[U8](h, Range[U8].through(253, 255, 5), [253])

    // step > 1 — unsigned descending
    _expect[USize](h, Range[USize].till(10, 0, 3), [10; 7; 4; 1])
    _expect[USize](h, Range[USize].through(9, 0, 3), [9; 6; 3; 0])

    // float
    _expect[F32](h, Range[F32].till(-0.1, 0.2, 0.1), [-0.1; 0.0; 0.1])
    _expect[F64](h, Range[F64].till(-0.1, 0.2, 0.1), [-0.1; 0.0; 0.1])
    _expect[F64](h, Range[F64].through(0.2, -0.1, 0.1), [0.2; 0.1; 0.0; -0.1])
    _expect[F32](h, Range[F32].through(0.2, -0.1, 0.1), [0.2; 0.1; 0.0; -0.1])
    _expect[F32](h, Range[F32].till(0.2, -0.1, 0.1), [0.2; 0.1; 0.0])
    _expect[F32](h, Range[F32].till(0.0, F32.epsilon(), F32.epsilon()), [0.0])
    _expect[F64](h, Range[F64].till(0.0, F64.epsilon(), F64.epsilon()), [0.0])

    // empty range on step <= 0
    _expect[USize](h, Range[USize].till(0, 10, 0), Array[USize])
    _expect[USize](h, Range[USize].through(0, 10, 0), Array[USize])
    _expect[I32](h, Range[I32].till(0, 10, -1), Array[I32])
    _expect[I32](h, Range[I32].through(0, 10, -1), Array[I32])

    // empty range on non-finite floats
    let p_inf = F64.max_value() + F64.max_value()
    let n_inf = -p_inf
    let nan = F64(0) / F64(0)
    _expect[F64](h, Range[F64].till(nan, 10, 1), Array[F64])
    _expect[F64](h, Range[F64].till(0, nan, 1), Array[F64])
    _expect[F64](h, Range[F64].till(0, 10, nan), Array[F64])
    _expect[F64](h, Range[F64].till(p_inf, 10, 1), Array[F64])
    _expect[F64](h, Range[F64].till(0, p_inf, 1), Array[F64])
    _expect[F64](h, Range[F64].till(0, 10, p_inf), Array[F64])
    _expect[F64](h, Range[F64].till(n_inf, 10, 1), Array[F64])
    _expect[F64](h, Range[F64].till(0, n_inf, 1), Array[F64])
    _expect[F64](h, Range[F64].till(0, 10, n_inf), Array[F64])
    _expect[F64](h, Range[F64].through(nan, 10, 1), Array[F64])
    _expect[F64](h, Range[F64].through(0, nan, 1), Array[F64])
    _expect[F64](h, Range[F64].through(0, 10, nan), Array[F64])
    _expect[F64](h, Range[F64].through(p_inf, 10, 1), Array[F64])
    _expect[F64](h, Range[F64].through(0, p_inf, 1), Array[F64])
    _expect[F64](h, Range[F64].through(0, 10, p_inf), Array[F64])
    _expect[F64](h, Range[F64].through(n_inf, 10, 1), Array[F64])
    _expect[F64](h, Range[F64].through(0, n_inf, 1), Array[F64])
    _expect[F64](h, Range[F64].through(0, 10, n_inf), Array[F64])

    // empty range on non-finite F32
    let f32_nan = F32(0) / F32(0)
    let f32_inf = F32.max_value() + F32.max_value()
    _expect[F32](h, Range[F32].till(f32_nan, 10, 1), Array[F32])
    _expect[F32](h, Range[F32].till(0, f32_inf, 1), Array[F32])
    _expect[F32](h, Range[F32].through(f32_nan, 10, 1), Array[F32])
    _expect[F32](h, Range[F32].through(0, f32_inf, 1), Array[F32])

    // U8 through with non-dividing step
    _expect[U8](h, Range[U8].through(0, 10, 3), [0; 3; 6; 9])

    // descending unsigned with step that wraps
    _expect[U8](h, Range[U8].till(5, 0, 3), [5; 2])
    _expect[U8](h, Range[U8].through(5, 0, 3), [5; 2])

    // I8 till full range
    let full_i8_till = Array[I8] .> concat(Range[I8].till(-128, 127))
    h.assert_eq[USize](full_i8_till.size(), 255)
    h.assert_eq[I8](full_i8_till(0)?, -128)
    h.assert_eq[I8](full_i8_till(254)?, 126)

    // F32 through single element
    _expect[F32](h, Range[F32].through(3.14, 3.14), [F32(3.14)])

    // float rewind
    let rf = Range[F64].till(0.0, 0.3, 0.1)
    while rf.has_next() do rf.next()? end
    rf.rewind()
    h.assert_eq[F64](rf.next()?, 0.0)

    // next() past end
    let r = Range[USize].till(0, 2)
    r.next()?
    r.next()?
    h.assert_false(r.has_next())
    try
      r.next()?
      h.fail("next() should error when range is exhausted")
    end

    // rewind
    let r2 = Range[USize].till(0, 3)
    r2.next()?
    r2.next()?
    r2.rewind()
    h.assert_eq[USize](r2.next()?, 0)

    // rewind on through
    let r3 = Range[USize].through(0, 2)
    while r3.has_next() do r3.next()? end
    r3.rewind()
    h.assert_eq[USize](r3.next()?, 0)

    // rewind after overflow-induced _done
    let r4 = Range[U8].through(253, 255)
    while r4.has_next() do r4.next()? end
    r4.rewind()
    _expect[U8](h, r4, [253; 254; 255])

    // rewind after descending unsigned overflow
    let r6 = Range[U8].through(2, 0)
    while r6.has_next() do r6.next()? end
    r6.rewind()
    _expect[U8](h, r6, [2; 1; 0])

    // through(n, n) at unsigned type boundary
    _expect[U8](h, Range[U8].through(255, 255), [255])
    _expect[U8](h, Range[U8].through(0, 0), [0])

    // through ascending with ISize
    _expect[ISize](h, Range[ISize].through(-3, 3), [-3; -2; -1; 0; 1; 2; 3])
    _expect[ISize](h, Range[ISize].through(3, -3), [3; 2; 1; 0; -1; -2; -3])

    // rewind does not resurrect an empty range from bad inputs
    let r5 = Range[USize].till(0, 10, 0)
    h.assert_false(r5.has_next())
    r5.rewind()
    h.assert_false(r5.has_next())

  fun _expect[A: (Real[A] val & Number)](
    h: TestHelper,
    range: Range[A],
    expected: Array[A] val
  ) =>
    let actual = Array[A] .> concat(range)
    h.assert_array_eq[A](expected, actual)

class \nodoc\ iso _TestRangeMonotonicity is Property3[U8, U8, U8]
  """
  Every element in a range is strictly greater (ascending) or strictly less
  (descending) than the one before it.
  """
  fun name(): String => "collections/Range/monotonicity"
  fun gen1(): Generator[U8] => Generators.u8()
  fun gen2(): Generator[U8] => Generators.u8()
  fun gen3(): Generator[U8] => Generators.u8(1)

  fun ref property3(from: U8, to: U8, step: U8, h: PropertyHelper) =>
    let elems = Array[U8] .> concat(Range[U8].till(from, to, step))
    try
      var i: USize = 1
      while i < elems.size() do
        if from < to then
          h.assert_true(elems(i)? > elems(i - 1)?)
        else
          h.assert_true(elems(i)? < elems(i - 1)?)
        end
        i = i + 1
      end
    end

class \nodoc\ iso _TestRangeThroughGeTill is Property3[U8, U8, U8]
  """
  `through` always yields at least as many elements as `till` for the same
  arguments, and the difference is at most one.
  """
  fun name(): String => "collections/Range/through_ge_till"
  fun gen1(): Generator[U8] => Generators.u8()
  fun gen2(): Generator[U8] => Generators.u8()
  fun gen3(): Generator[U8] => Generators.u8(1)

  fun ref property3(from: U8, to: U8, step: U8, h: PropertyHelper) =>
    let till_n = Array[U8] .> concat(Range[U8].till(from, to, step))
    let through_n = Array[U8] .> concat(Range[U8].through(from, to, step))
    h.assert_true(through_n.size() >= till_n.size())
    h.assert_true((through_n.size() - till_n.size()) <= 1)

class \nodoc\ iso _TestHeap is UnitTest
  fun name(): String => "collections/BinaryHeap"

  fun apply(t: TestHelper) ? =>
    _gen_test(t, Time.millis())?

  fun _gen_test(t: TestHelper, seed: U64) ? =>
    let rand = Rand(seed)
    let len = rand.int[USize](100)

    let ns = Array[USize](len)
    for _ in Range[USize].till(0, len) do
      ns.push(rand.int[USize](100))
    end

    _test_push[MinHeapPriority[USize]](t, ns)?
    _test_push[MaxHeapPriority[USize]](t, ns)?
    _test_append[MinHeapPriority[USize]](t, ns)?
    _test_append[MaxHeapPriority[USize]](t, ns)?
    _test_pop[MinHeapPriority[USize]](t, ns)?
    _test_pop[MaxHeapPriority[USize]](t, ns)?

  fun _test_push[P: BinaryHeapPriority[USize]](
    t: TestHelper, ns: Array[USize]) ?
  =>
    let h = BinaryHeap[USize, P](ns.size())
    for n in ns.values() do
      h.push(n)
      _verify[P](t, h)?
    end
    t.assert_eq[USize](h.size(), ns.size())

  fun _test_append[P: BinaryHeapPriority[USize]](
    t: TestHelper, ns: Array[USize]) ?
  =>
    let h = BinaryHeap[USize, P](ns.size())
    h.append(ns)
    t.assert_eq[USize](h.size(), ns.size())
    _verify[P](t, h)?

  fun _test_pop[P: BinaryHeapPriority[USize]](
    t: TestHelper, ns: Array[USize]) ?
  =>
    let h = BinaryHeap[USize, P](ns.size())
    h.append(ns)

    if ns.size() == 0 then return end

    var prev = h.pop()?
    _verify[P](t, h)?

    for _ in Range[USize].till(1, ns.size()) do
      let n = h.pop()?
      t.assert_true((prev == n) or P(prev, n))
      prev = n
      _verify[P](t, h)?
    end
    t.assert_eq[USize](h.size(), 0)

  fun _verify[P: BinaryHeapPriority[USize]]
    (t: TestHelper, h: BinaryHeap[USize, P], i: USize = 0) ?
  =>
    let a = (2 * i) + 1
    let b = a + 1

    if a < h.size() then
      t.assert_false(P(h._apply(a)?, h._apply(i)?))
      _verify[P](t, h, a)?
    end
    if b < h.size() then
      t.assert_false(P(h._apply(b)?, h._apply(i)?))
      _verify[P](t, h, b)?
    end

class \nodoc\ iso _TestFlags is UnitTest
  fun name(): String => "collections/Flags"

  fun apply(h: TestHelper) =>
    // t is for temporary.
    var t: _TestFlagsFlags = _TestFlagsFlags

    // As we want to test all binary combinations, we need four
    // flags to test the following combinations: 00 01 10 11
    //
    // Keeping these as let/val to ensure we don't accidentally
    // overwrite or mutate them.
    let set0011: _TestFlagsFlags =
      _TestFlagsFlags
        .> set(_TestFlagB)
        .> set(_TestFlagA)
    h.assert_eq[U8](set0011.value(), 0b0011)


    let set0101: _TestFlagsFlags =
      _TestFlagsFlags
        .> set(_TestFlagC)
        .> set(_TestFlagA)
    h.assert_eq[U8](set0101.value(), 0b0101)

    // Immutable Bitwise Operators: op_or, op_and, op_xor
    // 0b0011 or 0b0101
    h.assert_eq[U8](set0011.op_or(set0101).value(), 0b0111)

    // 0b0011 and 0b0101
    h.assert_eq[U8](set0011.op_and(set0101).value(), 0b0001)

    // 0b0011 xor 0b0101
    h.assert_eq[U8](set0011.op_xor(set0101).value(), 0b0110)

    // Immutable Bitwise Operators: add, sub
    // 0b0011 add 0b1000
    h.assert_eq[U8]((set0011 + _TestFlagD).value(), 0b1011)

    // 0b0011 sub 0b0001
    h.assert_eq[U8]((set0011 - _TestFlagA).value(), 0b0010)

    // Mutable Bitwise Operator: without
    // 0b0011 without 0b0101
    h.assert_eq[U8](set0011.without(set0101).value(), 0b0010)
    // 0b0101 without 0b0011
    h.assert_eq[U8](set0101.without(set0011).value(), 0b0100)

    // Mutable Operator: union
    t = set0011.clone()      // 0b0011
    t.union(set0101)         // 0b0101
    h.assert_eq[U8](t.value(), 0b0111)

    // a.union(b) == b.union(a)
    t = set0101.clone()      // 0b0101
    t.union(set0011)         // 0b0011
    h.assert_eq[U8](t.value(), 0b0111)

    // Mutable Operator: intersect
    t = set0011.clone()      // 0b0011
    t.intersect(set0101)     // 0b0101
    h.assert_eq[U8](t.value(), 0b0001)

    // a.intersect(b) == b.intersect(a)
    t = set0101.clone()      // 0b0101
    t.intersect(set0011)     // 0b0011
    h.assert_eq[U8](t.value(), 0b0001)

    // Mutable Operator: difference
    t = set0011.clone()              // 0b0011
    t.difference(set0101)            // 0b0101
    h.assert_eq[U8](t.value(), 0b0110)

    // a.difference(b) == b.difference(a) **symmetric difference**
    t = set0101.clone()      // 0b0101
    t.difference(set0011)    // 0b0011
    h.assert_eq[U8](t.value(), 0b0110)

    // Mutable Operator: remove
    t = set0011.clone()      // 0b0011
    t.remove(set0101)        // 0b0101
    h.assert_eq[U8](t.value(), 0b0010)

    // a.remove(b) != b.remove(a)
    t = set0101.clone()      // 0b0101
    t.remove(set0011)        // 0b0011
    h.assert_eq[U8](t.value(), 0b0100)

    // Mutable Operator: flip
    t = set0011.clone()
    h.assert_true(set0011 == t)                   // t = 0b0011
    t.flip(_TestFlagD)                            // flip 0b1000
                                                  // ------
    h.assert_true(set0011 != t)                   // t = 0b1011

                                                  // t = 0b1011
    t.flip(_TestFlagD)                            // flip 0b1000
                                                  // ------
    h.assert_true(set0011 == t)                   // t = 0b0011


    // Mutable Operator: all
    t.all()
    h.assert_true(t(_TestFlagA))
    h.assert_true(t(_TestFlagB))
    h.assert_true(t(_TestFlagC))
    h.assert_true(t(_TestFlagD))

    // Mutable Operator: clear
    t.clear()
    h.assert_false(t(_TestFlagA))
    h.assert_false(t(_TestFlagB))
    h.assert_false(t(_TestFlagC))
    h.assert_false(t(_TestFlagD))

    // Mutable Operator: set
    t .> set(_TestFlagA) .> set(_TestFlagD)
    h.assert_true(t(_TestFlagA))
    h.assert_false(t(_TestFlagB))
    h.assert_false(t(_TestFlagC))
    h.assert_true(t(_TestFlagD))

    // Check set for idempotency
    t .> set(_TestFlagA) .> set(_TestFlagD)
    h.assert_true(t(_TestFlagA))
    h.assert_false(t(_TestFlagB))
    h.assert_false(t(_TestFlagC))
    h.assert_true(t(_TestFlagD))

    // Mutable Operator: unset
    t .> unset(_TestFlagD)
    h.assert_true(t(_TestFlagA))
    h.assert_false(t(_TestFlagB))
    h.assert_false(t(_TestFlagC))
    h.assert_false(t(_TestFlagD))

    // Check unset for idempotency
    t .> unset(_TestFlagD)
    h.assert_true(t(_TestFlagA))
    h.assert_false(t(_TestFlagB))
    h.assert_false(t(_TestFlagC))
    h.assert_false(t(_TestFlagD))

    // Check instance creation default
    t = _TestFlagsFlags
    h.assert_false(t(_TestFlagA))
    h.assert_false(t(_TestFlagB))
    h.assert_false(t(_TestFlagC))
    h.assert_false(t(_TestFlagD))

    // Check instance creation with specified value
    t = _TestFlagsFlags(0b1001)
    h.assert_true(t(_TestFlagA))
    h.assert_false(t(_TestFlagB))
    h.assert_false(t(_TestFlagC))
    h.assert_true(t(_TestFlagD))

type _TestFlagsFlags is Flags[(_TestFlagA|_TestFlagB|_TestFlagC|_TestFlagD), U8]
primitive \nodoc\ _TestFlagA fun value(): U8 => 1
primitive \nodoc\ _TestFlagB fun value(): U8 => 2
primitive \nodoc\ _TestFlagC fun value(): U8 => 4
primitive \nodoc\ _TestFlagD fun value(): U8 => 8

type _TestMultiBitFlags is Flags[
  (_TestFlagX | _TestFlagY | _TestFlagXY | _TestFlagZ), U8]

primitive \nodoc\ _TestFlagX fun value(): U8 => 0b01
primitive \nodoc\ _TestFlagY fun value(): U8 => 0b10
primitive \nodoc\ _TestFlagXY fun value(): U8 => 0b11
primitive \nodoc\ _TestFlagZ fun value(): U8 => 0

class \nodoc\ iso _TestFlagsMultiBit is UnitTest
  """
  Flags.apply must check that all of a flag's bits are set, not just any of
  them. A multi-bit flag whose value spans several bits is only "set" when
  every one of those bits is present.
  """
  fun name(): String => "collections/Flags.apply_multibit"

  fun apply(h: TestHelper) =>
    // With only X set, apply(XY) must be false — only one of XY's two bits
    // is present.
    var f = _TestMultiBitFlags
    f.set(_TestFlagX)
    h.assert_true(f(_TestFlagX))
    h.assert_false(f(_TestFlagY))
    h.assert_false(f(_TestFlagXY))

    // With both X and Y set, apply(XY) must be true.
    f.set(_TestFlagY)
    h.assert_true(f(_TestFlagX))
    h.assert_true(f(_TestFlagY))
    h.assert_true(f(_TestFlagXY))

    // Unsetting one constituent makes the multi-bit flag false again.
    f.unset(_TestFlagX)
    h.assert_false(f(_TestFlagX))
    h.assert_true(f(_TestFlagY))
    h.assert_false(f(_TestFlagXY))

    // A zero-valued flag is vacuously set.
    let g = _TestMultiBitFlags
    h.assert_true(g(_TestFlagZ))
