class Counter
  var _n: U64 = 0

  fun ref inc(delta: U64) =>
    _n = _n + delta

  fun box value(): U64 =>
    _n

actor State[DataStructure: Any #any]
  var _state: DataStructure

  new create(state: DataStructure iso) =>
    _state = consume state

  be update(fn: {(DataStructure ref)} val) =>
    iftype DataStructure <: Any ref then
      fn(_state)
    end

  be inspect(fn: {(DataStructure box)} val) =>
    iftype DataStructure <: Any #read then
      fn(_state)
    end

primitive KeepVal
  fun pair[T](x: T val): (T val, T val) =>
    (x, x)

  fun narrow_iftype[T: Any #any, U: Any #any](u: U): (T val | None) =>
    iftype U <: T val then
      u
    else
      None
    end

  fun match_val[T: Any #any](x: Any val): Bool =>
    match x
    | let _: T val => true
    else
      false
    end

  fun cast_val[T: Any #any](x: Any val): T val ? =>
    x as T val

  fun match_arr_ref[T: Any #any](x: Any box): Bool =>
    match x
    | let _: Array[T ref] box => true
    else
      false
    end

  fun cast_arr_ref[T: Any #any](x: Any box): Array[T ref] box ? =>
    x as Array[T ref] box

actor Main
  let _env: Env
  var _extra_ok: Bool = false

  new create(env: Env) =>
    _env = env
    _env.exitcode(1)

    let c = recover iso Counter end
    let st = State[Counter ref](consume c)
    st.update({(s: Counter ref) => s.inc(19) })
    st.update({(s: Counter ref) => s.inc(23) })

    let self: Main tag = this
    st.inspect({(s: Counter box) =>
      self.check_counter(s.value())
    })

    (let a, let b) = KeepVal.pair[String ref]("ok")
    let pair_ok = (a == "ok") and (b == "ok")

    let taken_ok =
      match KeepVal.narrow_iftype[String ref, String val]("hi")
      | let s: String val => s == "hi"
      else
        false
      end
    let untaken_ok =
      match KeepVal.narrow_iftype[String ref, Counter ref](Counter)
      | None => true
      else
        false
      end
    let untaken_same_class_ok =
      match KeepVal.narrow_iftype[Counter ref, Counter ref](Counter)
      | None => true
      else
        false
      end
    let match_ok =
      KeepVal.match_val[String ref]("yes") and
      (not KeepVal.match_val[String ref](U64(1)))
    let cast_ok =
      try
        KeepVal.cast_val[String ref]("cast")? == "cast"
      else
        false
      end
    let cast_fail_ok =
      try
        KeepVal.cast_val[String ref](U64(1))?
        false
      else
        true
      end
    let arr_val: Array[String val] = Array[String val]
    let arr_ref: Array[String ref] = Array[String ref]
    let arr_match_ok =
      KeepVal.match_arr_ref[String val](arr_ref) and
      (not KeepVal.match_arr_ref[String val](arr_val))
    let arr_cast_ok =
      try
        KeepVal.cast_arr_ref[String val](arr_ref)?
        true
      else
        false
      end
    let arr_cast_fail_ok =
      try
        KeepVal.cast_arr_ref[String val](arr_val)?
        false
      else
        true
      end

    _extra_ok = pair_ok and taken_ok and untaken_ok and
      untaken_same_class_ok and match_ok and cast_ok and cast_fail_ok and
      arr_match_ok and arr_cast_ok and arr_cast_fail_ok

  be check_counter(actual: U64) =>
    if (actual == 42) and _extra_ok then
      _env.exitcode(0)
    else
      _env.out.print("expected 42 and extra_ok=true, got " + actual.string() +
        ", extra_ok=" + _extra_ok.string())
    end
