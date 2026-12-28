use "collections"

interface SS01Mappable[A]
  fun size_ss01(): USize
  fun map_ss01[B](): SS01Mappable[B]
  fun pair_ss01[C](): SS01Mappable[C]
  fun fold_ss01[D](): SS01Mappable[D]

class SS01One[A] is SS01Mappable[A]
  fun size_ss01(): USize => 1
  fun map_ss01[B](): SS01One[B] => SS01One[B]
  fun pair_ss01[C](): SS01One[C] => SS01One[C]
  fun fold_ss01[D](): SS01One[D] => SS01One[D]

class SS01Two[A]
  fun size_ss01(): USize => 2
  fun map_ss01[B](): SS01Two[B] => SS01Two[B]
  fun pair_ss01[C](): SS01Two[C] => SS01Two[C]
  fun fold_ss01[D](): SS01Two[D] => SS01Two[D]

interface SS01Reversible[A]
  fun size_ss01(): USize
  fun map_ss01[B](): SS01Reversible[B]
  fun rev_ss01(): SS01Reversible[this->A!]

class SS01Three[A]
  fun size_ss01(): USize => 3
  fun map_ss01[B](): SS01Three[B] => SS01Three[B]
  fun rev_ss01(): SS01Three[this->A!] => SS01Three[this->A!]

// Method names match collections.List so reach checks List <: SS01Flat.
interface SS01Flat[A]
  fun size(): USize
  fun filter(f: {(this->A!): Bool} box): SS01Flat[this->A!]^
  fun flat_map[B](f: {(this->A!): List[B]} box): SS01Flat[B]^

class SS01Four[A]
  fun size(): USize => 4
  fun filter(f: {(this->A!): Bool} box): SS01Four[this->A!]^ => SS01Four[this->A!]
  fun flat_map[B](f: {(this->A!): List[B]} box): SS01Four[B]^ => SS01Four[B]

interface SS01Pair[A, B]
  fun size_ss01(): USize
  fun map_left_ss01[C](): SS01Pair[C, B]
  fun map_right_ss01[C](): SS01Pair[A, C]
  fun swap_ss01(): SS01Pair[B, A]

class SS01Five[A, B]
  fun size_ss01(): USize => 5
  fun map_left_ss01[C](): SS01Five[C, B] => SS01Five[C, B]
  fun map_right_ss01[C](): SS01Five[A, C] => SS01Five[A, C]
  fun swap_ss01(): SS01Five[B, A] => SS01Five[B, A]

interface SS01Seqish[A]
  fun size_ss01(): USize
  fun rev_ss01(): SS01Seqish[this->A!]
  fun m0_ss01[B](): SS01Seqish[B]
  fun m1_ss01[B](): SS01Seqish[B]
  fun m2_ss01[B](): SS01Seqish[B]
  fun m3_ss01[B](): SS01Seqish[B]
  fun m4_ss01[B](): SS01Seqish[B]
  fun m5_ss01[B](): SS01Seqish[B]
  fun m6_ss01[B](): SS01Seqish[B]
  fun m7_ss01[B](): SS01Seqish[B]
  fun m8_ss01[B](): SS01Seqish[B]

class SS01Six[A]
  fun size_ss01(): USize => 6
  fun rev_ss01(): SS01Six[this->A!] => SS01Six[this->A!]
  fun m0_ss01[B](): SS01Six[B] => SS01Six[B]
  fun m1_ss01[B](): SS01Six[B] => SS01Six[B]
  fun m2_ss01[B](): SS01Six[B] => SS01Six[B]
  fun m3_ss01[B](): SS01Six[B] => SS01Six[B]
  fun m4_ss01[B](): SS01Six[B] => SS01Six[B]
  fun m5_ss01[B](): SS01Six[B] => SS01Six[B]
  fun m6_ss01[B](): SS01Six[B] => SS01Six[B]
  fun m7_ss01[B](): SS01Six[B] => SS01Six[B]
  fun m8_ss01[B](): SS01Six[B] => SS01Six[B]

primitive SS01Run
  fun apply(out: _SyncOut) =>
    let list = List[String]
    list.push("x")
    out.push("generic-methods-that-return-their-interface", list.size().string())

    _mappable(out, SS01One[String])
    _mappable(out, SS01Two[String])

    let reversible: SS01Reversible[String] = SS01Three[String]
    out.push("generic-methods-that-return-their-interface", reversible.rev_ss01().map_ss01[U8]().size_ss01().string())

    let flat: SS01Flat[String] = SS01Four[String]
    out.push("generic-methods-that-return-their-interface",
      flat.filter({(s: String): Bool => true })
        .flat_map[U8]({(s: String): List[U8] => List[U8] })
        .size().string())

    let pair: SS01Pair[U8, String] = SS01Five[U8, String]
    out.push("generic-methods-that-return-their-interface",
      pair.map_left_ss01[U16]().swap_ss01().map_right_ss01[U32]().size_ss01().string())

    let seqish: SS01Seqish[String] = SS01Six[String]
    out.push("generic-methods-that-return-their-interface", seqish.rev_ss01().m0_ss01[U8]().rev_ss01().m8_ss01[U16]().size_ss01().string())

  fun _mappable(out: _SyncOut, m: SS01Mappable[String]) =>
    out.push("generic-methods-that-return-their-interface", m.map_ss01[U8]().pair_ss01[U16]().fold_ss01[U32]().size_ss01().string())

primitive SS02Run
  fun apply(out: _SyncOut) =>
    SS02Foo[Array[String], String](["111"])
    out.exit("iftype-return-in-recover", 1)

primitive SS02Foo[A: Seq[B] ref, B: Comparable[B] #read]
  fun apply(a: A) =>
    let x: (String val | None) = recover val
      iftype A <: Array[B] then
        return None
      end
      "hello"
    end
    None

primitive SS03Run
  fun apply(out: _SyncOut) =>
    SS03Foo[Array[String], String](["111"])
    out.exit("iftype-return-in-resolved-branch", 1)

primitive SS03Foo[A: Seq[B] ref, B: Comparable[B] #read]
  fun apply(a: A) =>
    iftype A <: Array[B] then
      return None
    end
    None

type _SS05JsonNull    is None
type _SS05JsonBoolean is Bool
type _SS05JsonString  is String
type _SS05JsonNumber  is F64
type _SS05JsonArray   is Array[_SS05JsonEntity]
type _SS05JsonObject  is Map[_SS05JsonString, _SS05JsonEntity]

type _SS05JsonEntity is
  ( _SS05JsonNull
  | _SS05JsonBoolean
  | _SS05JsonString
  | _SS05JsonNumber
  | _SS05JsonArray
  | _SS05JsonObject)

primitive SS05Run
  fun apply(out: _SyncOut) =>
    let arr: _SS05JsonArray = _SS05JsonArray
    arr.push(F64(3.14))
    arr.push("hello")
    arr.push(true)
    arr.push(None)

    let inner: _SS05JsonArray = _SS05JsonArray
    inner.push(F64(1))
    inner.push(F64(2))
    arr.push(inner)

    let obj: _SS05JsonObject = _SS05JsonObject
    obj("count") = F64(arr.size().f64())
    obj("nested") = arr
    arr.push(obj)

    out.exit("recursive-type-alias-json-shape", arr.size().i32())

primitive SS06Run
  fun apply(out: _SyncOut) =>
    var list = List[I32]

    while list.size() < 2 do
      out.push("regression-1222", "could be infinite loop if the for loop is optimized out")

      for d in Range[I32].till(0, 2) do
        out.push("regression-1222", "running for loop...")
        list.push(d)
      end
    end

    out.push("regression-1222", "finished!")

class SS07C
  let n: U8 = 4
  fun box same(): this->SS07C => this
  fun it(): SS07It[this->SS07C] => SS07It[this->SS07C](this)

class SS07It[X: Any #read]
  let a: X
  new create(a': X) => a = a'
  fun get(): this->X => a

type SS07U is (SS07C ref | SS07C box)
type SS07A is (Array[U8] ref | Array[U8] val | Array[U8] box)
type SS07AA is SS07A
type SS07M is (Map[String, U8] val | Map[String, U8] box)
type SS07L is ({(U8): U8} val | {(U8): U8} box)
type SS07T is ((SS07C ref, U8) | (SS07C box, U8))

primitive SS07P
  fun sum(a: SS07AA): U8 =>
    var t: U8 = 0
    for v in a.values() do t = t + v end
    t + a.size().u8()
  fun map(m: SS07M): U8 =>
    var t: U8 = 0
    for (k, v) in m.pairs() do t = t + v end
    t + try m("a")? else 0 end
  fun call(l: SS07L): U8 => l(2)
  fun same(u: SS07U): SS07C box => u.same()
  fun through(u: SS07U): SS07C box => u.it().get()
  fun pair(t: SS07T): SS07T => t
  fun second(t: SS07T): U8 => t._2
  fun split(t: SS07T): U8 => (let a, let b) = t; a.n + b

primitive SS07Run
  fun apply(out: _SyncOut) =>
    out.push("value-of-redundant-union-alias", "sum " + SS07P.sum([1; 2; 3]).string())
    let m: Map[String, U8] = Map[String, U8]
    m("a") = 3
    out.push("value-of-redundant-union-alias", "map " + SS07P.map(m).string())
    out.push("value-of-redundant-union-alias", "call " + SS07P.call({(x) => x + 1}).string())
    out.push("value-of-redundant-union-alias", "same " + SS07P.same(SS07C).n.string())
    out.push("value-of-redundant-union-alias", "through " + SS07P.through(SS07C).n.string())
    let t: SS07T = (SS07C, 3)
    out.push("value-of-redundant-union-alias", "second " + SS07P.second(SS07P.pair(t)).string())
    out.push("value-of-redundant-union-alias", "split " + SS07P.split(t).string())
    let l: SS07L = {(x) => x + 2}
    out.push("value-of-redundant-union-alias", "literal " + l(1).string())
