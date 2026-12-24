interface val _HasU8
  fun u8(): U8

type _AliasIsect is (_HasU8 & Any val)

interface val _Empty

class _PartialTarget
  fun box pair(x: U32, y: U32): U32 =>
    (x * 100) + y

  fun box with_default(a: U32, b: U32 = (let k: U32 = 10; k + 5)): U32 =>
    a + b

class _IftypeWrapper[A: Any val]
  let _v: A

  new create(v: A) =>
    _v = v

  fun box run_u8(): U8 =>
    iftype A <: U8 val then
      let f = {()(_v, doubled: U8 = _v + _v): U8 => doubled}
      f()
    else
      0
    end

  fun box run_reassign(other: A): String =>
    iftype A <: Stringable val then
      let f = {()(c: Stringable = _v, _ = (c = other)): String => c.string()}
      f()
    else
      "none"
    end

  fun box run_empty(): A iftype A <: _Empty =>
    let f = {()(_v, copy: A = _v): A => copy}
    f()

  fun box run_empty(): A =>
    _v

  fun box run_isect(fail: Bool = false): A
    iftype A <: (_Empty & Any val) ?
  =>
    if fail then error end
    let o = object
      let copy: A = _v
      fun get(): A => copy
    end
    o.get()

  fun box run_isect(fail: Bool = false): A ? =>
    error

class _ThisFieldShadow
  let value: U32

  new create() =>
    value = 40

  fun box run(): (U32, U32) =>
    let o = object
      let value: U32 = 7
      let both: (U32, U32) = (this.value, value)
      fun get(): (U32, U32) => both
    end
    o.get()

actor Main
  new create(env: Env) =>
    // Earlier fields shadow outer vars without mutating them,
    // and self/forward references read the enclosing scope.
    var x: U32 = 100
    let y: U32 = 5
    let o = object
      var x: U32 = x + y
      let _a: U32 = (x = x + 10; x)
      let y: U32 = _a + 1
      fun get(): U32 => x + _a + y
    end
    // x in o: 105 -> 115, _a: 115, y: 116 => 346; outer x remains 100.
    env.out.print("obj=" + o.get().string() + " outer_x=" + x.string())

    // Chained lambda captures, shadowing without mutating outer var,
    // and `_ = expr` side effects in order.
    var lx: U32 = 50
    let f = {()(
      lx: U32 = lx + 1,
      a: U32 = 10,
      b: U32 = a + 5,
      _ = (a = 20; lx = lx + 9; a),
      c: U32 = a + b)
      : U32
    =>
      lx + a + b + c
    }
    // lx in f: 51 -> 60, a: 20, b: 15, c: 35 => 130; outer lx remains 50.
    env.out.print("lam=" + f().string() + " outer_lx=" + lx.string())

    // Nested capture without a value referencing an earlier capture.
    let nested = {()(a: U32 = 7, g: {(): U32} = {()(a): U32 => a * 2}): U32 =>
      g()
    }
    env.out.print("nested=" + nested().string())

    // Shadowing an outer iso local with consume keeps the outer iso intact.
    let msg: String iso = recover String .> append("outer") end
    let o2 = object
      let inner_len: USize =
        (
          var msg: String iso = recover String .> append("inner-val") end
          let taken: String val = consume msg
          taken.size()
        )
      fun len(): USize => inner_len
    end
    let outer_msg: String val = consume msg
    env.out.print("shadow=" + o2.len().string() + " outer=" + outer_msg)

    // Partial application: target parameter name `x` must not shadow caller
    // `x`, and omitted default arguments declaring locals compile and run.
    env.out.print("partial=" + _partial_test().string())

    // Fields with an intersection type, written out and through an alias, and
    // iftype captures of tuples and of a union of tuples, with a condition that
    // is an interface or an intersection.
    let isect = object
      let a: (_HasU8 & Any val) = U8(7)
      let b: _AliasIsect = U8(11)
      let sum: U8 = a.u8() + b.u8()
      fun get(): U8 => sum
    end
    let w_u8 = _IftypeWrapper[U8](3)
    let w_pair = _IftypeWrapper[(U32, U32)]((14, 28))
    (let p1, let p2) = w_pair.run_empty()
    let ut1: U32 =
      try
        let ut: (U32 | U64, U32 | U64) =
          _IftypeWrapper[((U32, U32) | (U64, U64))]((U32(4), U32(5)))
            .run_isect()?
        match ut._1
        | let v: U32 => v
        else
          0
        end
      else
        0
      end
    let abs_t: U32 =
      try
        let at: (U32, Any val) =
          _IftypeWrapper[(U32, Any val)]((U32(6), U32(7))).run_isect()?
        match at._2
        | let v: U32 => at._1 + v
        else
          0
        end
      else
        0
      end
    env.out.print(
      "isect=" + isect.get().string() +
        " u8=" + w_u8.run_u8().string() +
        " non_u8=" + w_pair.run_u8().string() +
        " pair=" + (p1 + p2).string() +
        " ut1=" + ut1.string() +
        " abs=" + abs_t.string() +
        " u64=" + _IftypeWrapper[U64](42).run_reassign(99))

    (let enclosing_val, let literal_val) = _ThisFieldShadow.run()
    env.out.print(
      "this_field=" + enclosing_val.string() +
        " literal_field=" + literal_val.string())

  fun _partial_test(): U32 =>
    let target: _PartialTarget val = _PartialTarget
    let x: U32 = 42
    let k: U32 = 99
    let p = target~pair(1, x)
    let pd = target~with_default(7)
    p() + pd() + k
