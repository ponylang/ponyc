// A lambda or an object literal in another one uses variables from outside of
// both. Each printed line is what one form gives.
use "collections"

class Box8
  var v: U64
  new create(v': U64) => v = v'

interface HasN
  fun n(): U64 => 100

actor Main
  let _env: Env
  let _f: U64 = 50
  var _sum: U64 = 0
  var _done: U64 = 0

  new create(env: Env) =>
    _env = env
    let n: U64 = 7
    let s: String = "s"
    let b: Box8 ref = Box8(3)

    // each nesting form
    p("lambda in lambda", {(): U64 => {(): U64 => n}() }())
    p("three deep",
      {(): U64 => {(): U64 => {(): U64 => n + s.size().u64() }() }() }())
    p("object in object", object
      fun apply(): U64 => object fun get(): U64 => n end.get()
    end())
    p("lambda in object", object fun apply(): U64 => {(): U64 => n}() end())
    p("object in lambda", {(): U64 => object fun apply(): U64 => n end() }())
    p("field init in object in lambda", {(): U64 =>
      object
        let g: U64 = n
        fun apply(): U64 => g
      end() }())
    p("lambda in field init", object
      let g: {(): U64} val = {(): U64 => n}
      fun apply(): U64 => g()
    end())
    p("lambda in capture value", {()(h = {(): U64 => n}): U64 => h() }())
    p("ref through two", {(): U64 => {(): U64 => b.v}() }())
    p("field of the class", {(): U64 => {(): U64 => _f}() }())
    p("explicit inside", {(): U64 => {()(n): U64 => n}() }())
    p("explicit outside", {()(n): U64 => {(): U64 => n}() }())
    p("explicit same name", {(): U64 => {()(n = n): U64 => n}() }())
    p("explicit same name, three deep",
      {(): U64 => {(): U64 => {()(n = n): U64 => n}() }() }())
    p("explicit other name", {(): U64 => {()(m = n): U64 => m}() }())
    p("env", {(): U64 => {(): U64 => env.out.print("printed"); 1}() }())

    // names that the inner one declares
    p("own local", {(): U64 => {(): U64 => let n: U64 = 1; n}() }())
    p("own param", {(): U64 => {(n: U64): U64 => n}(2) }())
    p("own field", {(): U64 => object
      let n: U64 = 3
      fun apply(): U64 => n
    end() }())
    p("own method param",
      {(): U64 => object fun apply(n: U64): U64 => n end(5) }())
    p("local of the middle one",
      {(): U64 => let n: U64 = 6; {(): U64 => n}() }())
    p("own for", {(): U64 => {(): U64 =>
      var t: U64 = 0
      for n in Range[U64].till(0, 4) do t = t + n end
      t }() }())
    p("own match", {(): U64 => {(): U64 =>
      let x: (U64 | None) = 9
      match x | let n: U64 => n else 0 end }() }())
    p("own with", {(): U64 => {(): U64 =>
      with n = object fun dispose() => None fun q(): U64 => 8 end do n.q() end }() }())
    p("tuple local",
      {(): U64 => {(): U64 => (let n, let m) = (U64(1), U64(2)); n + m}() }())

    // the inner one declares the name in another place, or not at all
    p("local ended before", {(): U64 =>
      {(): U64 => (if true then let n: U64 = 1; n else 0 end) }()
        + {(): U64 => n}() }())
    p("one path",
      {(): U64 => {(): U64 => if n > 5 then let q = n; q else n + 1 end}() }())
    p("own ifdef name",
      {(): U64 => {(): U64 => ifdef not "n" then n else 0 end}() }())

    // an inherited method has the name
    p("inherited",
      {(): U64 => object is HasN fun apply(): U64 => n() end() }())

    generic[String]("g")

    // assignment changes the inner copy
    var w: U64 = 1
    let changed = {ref(): U64 => {ref(): U64 => w = w + 1; w}() }
    p("inner copy", changed() + changed() + w)

    // consume through two
    let i: Array[U8] iso = recover [as U8: 1; 2] end
    p("iso as tag", {()(z = consume i): U64 => {(): U64 => digestof z; 2}() }())

    // actors, which run in any order
    let main: Main = this
    object
      let l: {(): U64} val = {(): U64 => n}
      let o: U64 = object fun g(): U64 => n + 1 end.g()
      be apply() => main.done(l() + o)
    end()
    object
      be apply() => main.done({(): U64 => {(): U64 => n * 100}() }())
    end()
    {() => object be apply() => main.done(n * 10000) end() }()

  be done(v: U64) =>
    _sum = _sum + v
    _done = _done + 1
    if _done == 3 then p("actors", _sum) end

  fun generic[A: Stringable val](a: A) =>
    p("generic", {(): U64 => {(): U64 => a.string().size().u64()}() }())

  fun p(name: String, v: U64) =>
    _env.out.print(name + " = " + v.string())
