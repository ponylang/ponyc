// Each constructor jumps away on every path, and each path that returns
// defines every field. Main joins the field values in a fixed order, so a
// value from the wrong path changes the result.
class D
  let x: U8
  let y: U8

  new create(c: Bool) =>
    if c then
      x = 1
      y = 2
      return
    else
      x = 3
      y = 4
      return
    end

class R
  let x: U8

  new create(c: Bool) ? =>
    if c then
      x = 5
      return
    else
      error
    end

class T
  let x: U8

  new create(c: Bool) =>
    try
      if c then error end
      return
    else
      return
    then
      x = 6
    end

struct S
  var x: U8

  new create(c: Bool) ? =>
    if c then
      x = 7
      return
    else
      error
    end

primitive P
  new create(c: Bool) ? =>
    if c then
      return
    else
      error
    end

struct S0
  new create(c: Bool) ? =>
    if c then
      return
    else
      error
    end

actor E
  let _x: U8

  new create(c: Bool, main: Main) =>
    if c then
      _x = 8
      main.done(_x)
      return
    else
      _x = 9
      main.done(_x)
      return
    end

actor Main
  let _env: Env
  let _digits: String ref = String
  var _done: USize = 0

  new create(env: Env) =>
    _env = env
    let a = D(true)
    let b = D(false)
    let r =
      try
        R(true)?.x
      else
        0
      end
    let r_error =
      try
        R(false)?.x
      else
        9
      end
    let s =
      try
        S(true)?.x
      else
        0
      end
    let s_error =
      try
        S(false)?.x
      else
        9
      end
    let p = try P(true)?; U8(1) else U8(0) end
    let p_error = try P(false)?; U8(1) else U8(0) end
    let s0 = try S0(true)?; U8(1) else U8(0) end
    let s0_error = try S0(false)?; U8(1) else U8(0) end

    for v in [a.x; a.y; b.x; b.y; r; r_error; T(true).x; T(false).x; s
      s_error; p; p_error; s0; s0_error].values()
    do
      _digits.append(v.string())
    end
    E(true, this)

  be done(x: U8) =>
    _digits.append(x.string())
    _done = _done + 1

    if _done == 1 then
      E(false, this)
    else
      _env.exitcode(if _digits == "1234596679101089" then 1 else 0 end)
    end
