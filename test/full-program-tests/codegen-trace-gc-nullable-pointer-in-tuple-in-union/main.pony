use @pony_exitcode[None](code: I32)

// Each field holds a union with a tuple member that contains a
// NullablePointer, directly or in a nested tuple or union. Only that tuple
// reaches the struct and its String. The Main actor's GC must trace the struct
// through the NullablePointer. If it doesn't, it frees the struct and its
// String while the Main actor still reaches them, and the Strings that churn
// allocates reuse their memory. _reordered holds a
// NullablePointer[G[(None | String val)]] where its type says
// NullablePointer[G[(String val | None)]]: the same type, but each has its own
// descriptor, and the GC must trace either. _none holds a null
// NullablePointer: if the GC traces it, the program crashes.

primitive Exp
  fun apply(): String val =>
    "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789abcdefghijklmnopqrstuvwxyz"

struct S
  var s: String ref = String .> append(Exp())

struct G[A]
  var s: String ref = String .> append(Exp())

type NP is NullablePointer[S]

actor Main
  var _plain: ((NullablePointer[S] ref, U32) | None) = None
  var _second: ((U32, NullablePointer[S] ref) | None) = None
  var _nested: (((NullablePointer[S] ref, U32), U32) | None) = None
  var _alias: ((NP, U32) | None) = None
  var _element: ((((NullablePointer[S] ref, U32) | None), U32) | None) = None
  var _reordered:
    ((NullablePointer[G[(String val | None)]] ref, U32) | None) = None
  var _none: ((NullablePointer[S] ref, U32) | None) = None

  new create(env: Env) =>
    _plain = (NullablePointer[S](S), U32(7))
    _second = (U32(7), NullablePointer[S](S))
    _nested = ((NullablePointer[S](S), U32(7)), U32(8))
    _alias = (NP(S), U32(7))
    _element = ((NullablePointer[S](S), U32(7)), U32(8))
    let g: (NullablePointer[G[(None | String val)]] ref, U32) =
      (NullablePointer[G[(None | String val)]](G[(None | String val)]), 7)
    _reordered = g
    _none = (NullablePointer[S].none(), U32(7))
    churn(0)

  be churn(n: USize) =>
    var i: USize = 0
    while i < 2000 do
      let s = String(256)
      s.append("zzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzz")
      i = i + 1
    end

    if n < 200 then
      churn(n + 1)
    else
      @pony_exitcode(check())
    end

  fun ref check(): I32 =>
    match _plain
    | (let p: NullablePointer[S] ref, _) => if not intact(p) then return 1 end
    else
      return 2
    end

    match _second
    | (_, let p: NullablePointer[S] ref) => if not intact(p) then return 3 end
    else
      return 4
    end

    match _nested
    | ((let p: NullablePointer[S] ref, _), _) =>
      if not intact(p) then return 5 end
    else
      return 6
    end

    match _alias
    | (let p: NP, _) => if not intact(p) then return 7 end
    else
      return 8
    end

    match _element
    | ((let p: NullablePointer[S] ref, _), _) =>
      if not intact(p) then return 9 end
    else
      return 10
    end

    match _reordered
    | (let p: NullablePointer[G[(String val | None)]] ref, _) =>
      try
        if p()?.s != Exp() then return 11 end
      else
        return 11
      end
    else
      return 12
    end

    match _none
    | (let p: NullablePointer[S] ref, _) =>
      if not p.is_none() then return 13 end
    else
      return 14
    end

    0

  fun intact(p: NullablePointer[S] box): Bool =>
    try
      p()?.s == Exp()
    else
      false
    end
