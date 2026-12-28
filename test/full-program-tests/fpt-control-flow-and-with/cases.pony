type CF01MyBool is Bool
type CF01MyBool2 is CF01MyBool

class CF01Main
  let _out: _SyncOut

  new create(out: _SyncOut) =>
    _out = out
    let f: CF01MyBool = false
    let t: CF01MyBool = true
    let f2: CF01MyBool2 = false
    out.push("bool-alias-short-circuit", "and " + (f and right()).string())
    out.push("bool-alias-short-circuit", "or " + (t or right()).string())
    out.push("bool-alias-short-circuit", "chained alias and " + (f2 and right()).string())
    out.push("bool-alias-short-circuit", "deciding right and " + (t and right()).string())
    out.push("bool-alias-short-circuit", "deciding right or " + (f or right()).string())
    out.push("bool-alias-short-circuit", "chained alias or " + (f2 or right()).string())
    out.push("bool-alias-short-circuit", "type argument and " + generic[CF01MyBool](false).string())
    var b: CF01MyBool = true
    out.push("bool-alias-short-circuit", "left first " + (b and (b = false)).string())

  fun ref generic[B: Bool val](b: B): Bool =>
    b and right()

  fun ref right(): Bool =>
    _out.push("bool-alias-short-circuit", "right side ran")
    true

primitive CF01Run
  fun apply(out: _SyncOut) =>
    CF01Main(out)

primitive _CF02Bad
  fun apply(): U64 ? => error

class _CF02Counted
  let _main: CF02Main ref
  new create(main: CF02Main ref) => _main = main
  fun ref dispose() => _main.disposed()

class CF02Main
  var _order: U64 = 0
  var _thens: U64 = 0
  var _disposes: U64 = 0

  new create(out: _SyncOut) =>
    let v = while true do
      try
        break note(1)
      then
        if _order > 0 then note(2) end
      end
    else
      U64(0)
    end

    var n: USize = 0
    while n < 1 do
      n = n + 1
      try
        break _CF02Bad()?
      then
        _thens = _thens + 1
      end
    end

    n = 0
    while n < 1 do
      n = n + 1
      try
        with c = _CF02Counted(this) do
          break _CF02Bad()?
        end
      end
    end

    let ok = (_order == 12) and (v == 1) and (_thens == 1) and (_disposes == 1)
    out.exit("break-value-before-then", if ok then 1 else 2 end)

  fun ref disposed() =>
    _disposes = _disposes + 1

  fun ref note(n: U64): U64 =>
    _order = (_order * 10) + n
    n

primitive CF02Run
  fun apply(out: _SyncOut) =>
    CF02Main(out)

class CF03Log
  let _out: _SyncOut

  new create(out: _SyncOut) =>
    _out = out

  fun ref apply(s: String): String =>
    _out.push("dontcare-capture-runs-its-value", s)
    s

  fun ref fails(s: String): String ? =>
    _out.push("dontcare-capture-runs-its-value", s)
    error

primitive CF03Run
  fun apply(out: _SyncOut) =>
    let log = CF03Log(out)

    let typed =
      {()(a = log("1"), _ = log("2"), b = log("3"), _: String = log("4"))
        : String
      =>
        a + b
      }
    log("the lambda is made")
    log(typed())
    log(typed())

    let only = {()(_ = log("only")) => None}
    only()

    let caught = {()(_ = try log.fails("fails")? else log("caught") end) => None}
    caught()

    try
      let never = {()(_ = log.fails("fails again")?, _ = log("never")) => None}
      never()
      log("not reached")
    else
      log("the lambda isn't made")
    end

class CF04B

primitive CF04Run
  fun apply(out: _SyncOut) =>
    if true
    then _ = CF04B
    end
    out.exit("if-block-ending-with-dont-care-assign", 0)

class CF05D
  let _counter: CF05Counter
  new create(counter: CF05Counter) => _counter = counter
  fun ref dispose() => _counter.n = _counter.n + 8

class CF05Counter
  var n: I32 = 0

primitive CF05P
  fun fail() ? => error

primitive CF05Run
  fun apply(out: _SyncOut) =>
    let counter: CF05Counter ref = CF05Counter

    while true do
      try
        while false do None else break end
      then
        counter.n = counter.n + 1
      end
    end

    var i: USize = 0
    while i < 1 do
      i = i + 1
      try
        while false do None else continue end
      then
        counter.n = counter.n + 2
      end
    end

    while true do
      try
        repeat continue until true else break end
      then
        counter.n = counter.n + 4
      end
    end

    while true do
      with d = CF05D(counter) do
        while false do None else break end
      end
    end

    let r: I32 =
      while true do
        try
          while false do None else break I32(32) end
        then
          counter.n = counter.n + 16
        end
        I32(0)
      else
        I32(0)
      end
    counter.n = counter.n + r

    try
      while true do
        try
          while false do None else break end
        then
          counter.n = counter.n + 64
          CF05P.fail()?
        end
      end
    else
      counter.n = counter.n + 128
    end

    out.exit("jump-from-loop-else-runs-cleanup", counter.n)

primitive CF06Run
  fun apply(env: Env, out: _SyncOut) =>
    let no_args = env.args.size() == 0
    let r =
      try
        repeat
          if no_args then continue end
          break U8(3)
        until true else
          error
        end
      else
        U8(0)
      end
    let w = try while true do break U8(4) else error end else U8(0) end

    let c = try repeat error until false end else U8(0) end

    if (r == 3) and (w == 4) and (c == 0) then
      out.exit("loop-break-value-with-jumps-away-else", 42)
    end

primitive CF07Run
  fun apply(out: _SyncOut) =>
    var r: I32 = 0

    var n: USize = 0
    while (if n > 2 then break end; n = n + 1; true) do None end
    if n == 3 then r = r + 1 end

    var m: USize = 0
    let s =
      while
        m = m + 1
        if m == 2 then continue end
        m == 1
      do
        "body"
      else
        "else"
      end
    if s == "else" then r = r + 2 end

    try
      while true do
        let v =
          while (if true then break U64(42) end; true) do
            error
          else
            error
          end
        if v == 42 then r = r + 4 end
        break
      end
    end

    var k: USize = 0
    let w: USize =
      try
        repeat
          k = k + 1
          if k < 3 then continue end
          error
        until (if k > 0 then break USize(42) end; false) else error end
      else
        0
      end
    if w == 42 then r = r + 8 end

    out.exit("loop-condition-break-continue", r)

primitive _CF08Go
  fun apply(): Bool => true

primitive CF08Run
  fun apply(out: _SyncOut) =>
    let x: (U8 | U16 | U32) =
      repeat
        if _CF08Go() then break U8(1) end
        if not _CF08Go() then continue end
        U16(2)
      until true
      else
        U32(3)
      end
    match x
    | let _: U8 => out.exit("repeat-break-union-accumulator", 1)
    | let _: U16 => out.exit("repeat-break-union-accumulator", 1)
    | let _: U32 => out.exit("repeat-break-union-accumulator", 1)
    end

primitive CF09P
  fun add(a: U64, b: U64 = 0): U64 => a + b
  fun default(a: U64 = (let k: U64 = 4; k + 1)): U64 => a

trait CF09Doubler
  fun double(a: U64): U64 => CF09P.add((let k: U64 = a; k), (let k: U64 = a; k))

class CF09Cell is CF09Doubler
  var total: U64 = 0
  new create() => None
  fun ref update(i: U64, value: U64) => total = i + value
  fun read(): U64 => total
  fun dispose() => None

class CF09Counter
  let first: U64 = (let x: U64 = 10; x * 2)
  let second: U64 = CF09P.add(let x: U64 = 1; x, first)
  var third: U64 = 0

  new create(x: U64) =>
    third = x

  new other() =>
    let x: U64 = 7
    third = x

class CF09Iter
  var _n: U64
  new create(n: U64) => _n = n
  fun has_next(): Bool => _n > 0
  fun ref next(): U64 => _n = _n - 1

primitive CF09Run
  fun apply(out: _SyncOut) =>
    let a: U64 = (let t: U64 = 1; t) + (let t: U64 = 2; t)
    let b = CF09P.add((let t: U64 = 3; t), (let t: U64 = 4; t))
    let c = ((let t: U64 = 5; t), (let t: U64 = 6; t))
    let t: U64 = a + b + c._1 + c._2

    var loops: U64 = 0
    var left: U64 = 3
    while (let more = left > 0; left = left - 1; more) do
      loops = loops + 1
    end

    var sum: U64 = 0
    for v in (let from: U64 = 3; CF09Iter(from)) do
      sum = sum + v
    end

    let m =
      match (let k: U64 = 2; k + 1)
      | let v: U64 if (let k: U64 = 3; v == k) => v
      else 0
      end

    var late: U64
    let d = (let k: U64 = 5; late = k; k)

    var plain: U64 = 0
    if let k: U64 = 1; k == 1 then
      plain = plain + k
    end
    let elseif_val: U64 =
      if let k: U64 = 10; false then
        k
      elseif let j: U64 = k + 5; j == 15 then
        k + j
      else
        0
      end
    let elseif_else: U64 =
      if let k: U64 = 10; false then
        k
      elseif let j: U64 = k + 5; j == 0 then
        0
      else
        k + j + 1
      end
    var while_sum: U64 = 0
    while let k: U64 = plain; k < 3 do
      while_sum = while_sum + k
      plain = plain + 1
    end
    let while_else: U64 =
      while let k: U64 = 9; false do
        0
      else
        k
      end
    var iter_n: U64 = 2
    let while_cont_else: U64 =
      while let k: U64 = iter_n; k > 0 do
        iter_n = iter_n - 1
        continue
      else
        k + 4
      end
    let src_bytes: String = "ab"
    var pos: USize = 0
    var scanned: U64 = 0
    try
      while let k: U8 = src_bytes(pos)?; (k >= 'a') and (k <= 'z') do
        scanned = scanned + k.u64()
        pos = pos + 1
      end
    end
    match let k: U64 = plain; k
    | let v: U64 if let k: U64 = v + 1; k == 4 => plain = plain + k
    end

    repeat plain = plain + 1 until (let k: U64 = plain; k > 4) end

    let cell = CF09Cell
    cell(1) = (let k: U64 = 2; k)
    with w = (let k: CF09Cell = cell; k) do plain = plain + w.read() end
    let partial = (let k: CF09P = CF09P; k)~add((let k: U64 = 2; k))
    let extra = CF09P.default() + cell.double(3) + partial(3)

    let one = CF09Counter(4)
    let two = CF09Counter.other()

    if
      (t == 21) and (loops == 3) and (sum == 6) and (m == 3) and (late == 5)
        and (d == 5) and (one.first == 20) and (one.second == 21)
        and (one.third == 4) and (two.third == 7) and (plain == 11)
        and (elseif_val == 25) and (elseif_else == 26) and (while_sum == 3)
        and (while_else == 9) and (while_cont_else == 4)
        and (scanned == (U64('a') + U64('b'))) and (extra == 16)
    then
      out.exit("sub-expression-scopes", 1)
    end

class CF10R
  var thens: I32 = 0
  var afters: I32 = 0
  var fells: I32 = 0
  var inner_thens: I32 = 0

  fun ref f(n: USize) =>
    var outer: USize = 0
    while outer < 3 do
      outer = outer + 1
      try
        while true do
          if n < 100 then return end
        end
      then
        thens = thens + 1
        if outer < 100 then break end
      end
      afters = afters + 1
    end
    fells = fells + 1

  fun ref g(n: USize) =>
    var outer: USize = 0
    while outer < 2 do
      outer = outer + 1
      var inner: USize = 0
      try
        while inner < 3 do
          inner = inner + 1
          if n < 100 then return end
        end
      then
        thens = thens + 10
        if outer < 100 then continue end
      end
      afters = afters + 100
    end
    fells = fells + 1

  fun ref h(n: USize): I32 =>
    let r: I32 =
      while true do
        try
          try
            while true do
              if n < 100 then return 1 end
            end
          then
            inner_thens = inner_thens + 1
            if n < 50 then break I32(6) end
          end
        then
          if n < 10 then break I32(7) end
        end
        I32(0)
      else
        I32(0)
      end
    r

primitive CF10Run
  fun apply(out: _SyncOut) =>
    let r: CF10R ref = CF10R
    r.f(0)
    r.g(0)
    let hs = r.h(5) + r.h(20) + r.h(60)
    out.exit("then-clause-jump-targets-its-own-loop", r.thens + r.afters + r.fells + hs + (r.inner_thens * 20))

primitive CF11Bad
  fun apply() ? => error

class CF11D
  let _log: Array[String] ref
  new create(log: Array[String] ref) => _log = log
  fun ref dispose() => _log.push("dispose")

class CF11Runner
  let log: Array[String] = Array[String]

  fun ref trace(): String =>
    let s = recover trn String end
    for x in log.values() do s.append(x); s.append(" ") end
    log.clear()
    consume s

  fun ref error_in_then() =>
    try
      try
        log.push("body")
        if log.size() > 100 then error end
      else
        log.push("else")
      then
        log.push("then")
        CF11Bad()?
      end
    else
      log.push("outer")
    end

  fun ref partial_call_in_else() =>
    try
      try error else CF11Bad()? then log.push("then") end
    else
      log.push("outer")
    end

  fun ref error_through_nested_else() =>
    try
      try
        error
      else
        try error else error then log.push("inner") end
      then
        log.push("outer")
      end
    end

  fun ref error_in_with() =>
    try
      with d = CF11D(log) do error end
    end

  fun ref error_in_then_on_return(): String =>
    try
      try
        if log.size() > 100 then error end
        return "returned"
      then
        log.push("then")
        CF11Bad()?
      end
    else
      log.push("outer")
    end
    "fell through"

  fun ref error_in_outer_then_on_nested_return(): String =>
    try
      try
        error
      else
        try
          if log.size() > 100 then error end
          return "returned"
        else
          log.push("inner else")
        then
          log.push("inner then")
        end
      then
        log.push("outer then")
        CF11Bad()?
      end
    else
      log.push("outermost")
    end
    "fell through"

  fun ref error_in_then_on_continue() =>
    var i: USize = 0
    try
      while i < 2 do
        i = i + 1
        try
          if log.size() > 100 then error end
          continue
        then
          log.push("then")
          if i == 2 then CF11Bad()? end
        end
      end
    else
      log.push("outer")
    end

  fun ref partial_error_in_then() ? =>
    try
      log.push("body")
      if log.size() > 100 then error end
    then
      log.push("then")
      CF11Bad()?
    end

  fun ref error_from_else_then_then() =>
    try
      try error else error then log.push("then"); CF11Bad()? end
    else
      log.push("outer")
    end

  fun ref error_in_nested_with() =>
    try
      with a = CF11D(log) do
        with b = CF11D(log) do error end
      end
    end

  fun ref error_in_then_on_return_from_else(c: Bool): String =>
    try
      try
        error
      else
        if c then error end
        return "returned"
      then
        log.push("then")
        CF11Bad()?
      end
    else
      log.push("outer")
    end
    "fell through"

  fun ref break_from_with() =>
    while true do
      with d = CF11D(log) do break end
    end

primitive CF11Run
  fun apply(out: _SyncOut) =>
    let r = CF11Runner
    var failed: I32 = 0

    r.error_in_then()
    if (failed == 0) and (r.trace() != "body then outer ") then failed = 1 end

    r.partial_call_in_else()
    if (failed == 0) and (r.trace() != "then outer ") then failed = 2 end

    r.error_through_nested_else()
    if (failed == 0) and (r.trace() != "inner outer ") then failed = 3 end

    r.error_in_with()
    if (failed == 0) and (r.trace() != "dispose ") then failed = 4 end

    let v = r.error_in_then_on_return()
    if (failed == 0) and
      ((r.trace() != "then outer ") or (v != "fell through"))
    then
      failed = 5
    end

    r.break_from_with()
    if (failed == 0) and (r.trace() != "dispose ") then failed = 6 end

    r.error_in_then_on_continue()
    if (failed == 0) and (r.trace() != "then then outer ") then failed = 7 end

    try r.partial_error_in_then()? end
    if (failed == 0) and (r.trace() != "body then ") then failed = 8 end

    r.error_from_else_then_then()
    if (failed == 0) and (r.trace() != "then outer ") then failed = 9 end

    r.error_in_nested_with()
    if (failed == 0) and (r.trace() != "dispose dispose ") then failed = 10 end

    let w = r.error_in_outer_then_on_nested_return()
    if (failed == 0) and
      ((r.trace() != "inner then outer then outermost ")
        or (w != "fell through"))
    then
      failed = 11
    end

    let x = r.error_in_then_on_return_from_else(false)
    if (failed == 0) and
      ((r.trace() != "then outer ") or (x != "fell through"))
    then
      failed = 12
    end

    out.exit("try-then-and-dispose-run-once", failed)

primitive CF12Run
  fun apply(out: _SyncOut) =>
    var r: I32 = 0
    while true do
      try
        if Bool(false) then error end
        break
      then
        r = 42
      end
    end
    out.exit("try-then-clause-break", r)

primitive CF13Run
  fun apply(out: _SyncOut) =>
    var r: I32 = 0
    while true do
      try
        try
          if Bool(false) then error end
          break
        end
      then
        r = 42
      end
    end
    out.exit("try-then-clause-break-nested", r)

primitive CF14Run
  fun apply(out: _SyncOut) =>
    var r: I32 = 0
    while r == 0 do
      try
        if Bool(false) then error else r = 1 end
        continue
      then
        r = 42
      end
    end
    out.exit("try-then-clause-continue", r)

primitive CF15Run
  fun apply(out: _SyncOut) =>
    var r: I32 = 0
    while r == 0 do
      try
        if Bool(true) then
          try
            if Bool(false) then error else r = 1 end
            continue
          end
        end
      then
        r = 42
      end
    end
    out.exit("try-then-clause-continue-nested", r)

primitive CF16Run
  fun apply(out: _SyncOut) =>
    try
      if false then error end
      return
    then
      out.exit("try-then-clause-return", 42)
    end
    out.exit("try-then-clause-return", 0)

primitive CF17Run
  fun apply(out: _SyncOut) =>
    try
      try
        if false then error end
        return
      end
    then
      out.exit("try-then-clause-return-nested", 42)
    end
    out.exit("try-then-clause-return-nested", 0)

primitive CF18Run
  fun apply(env: Env, out: _SyncOut) =>
    let c = env.args.size() > 0
    var y: String
    let r = while true do
      try
        if c then break USize(1) end
        y = "a"
        error
      then
        y = "t"
      end
      break USize(0)
    else
      y = "e"
      USize(0)
    end

    if (r == 1) and (y == "t") then
      out.exit("try-then-defines-on-break-path", 42)
    end

class CF19Main
  var _wrong: I32 = 0
  var _then: U64 = 0

  new create(out: _SyncOut) =>
    check(returns(), 4)
    check(_then, 5)
    try
      errors()?
      _wrong = _wrong + 1
    end
    check(_then, 13)
    if _wrong == 0 then out.push("try-then-local-name-in-body", "ok") else out.exit("try-then-local-name-in-body", _wrong) end

  fun ref returns(): U64 =>
    try
      let t: String = "body"
      if t.size() > 0 then return t.size().u64() end
      error
    else
      U64(1)
    then
      let t: (U64, U64, U64, U64) = (1, 2, 3, 4)
      _then = t._1 + t._4
    end

  fun ref errors(): U64 ? =>
    try
      error
    else
      let t: String = "else"
      if t.size() > 0 then error end
      U64(9)
    then
      let t: (U64, U64, U64, U64) = (5, 6, 7, 8)
      _then = t._1 + t._4
    end

  fun ref check(got: U64, expected: U64) =>
    if got != expected then _wrong = _wrong + 1 end

primitive CF19Run
  fun apply(out: _SyncOut) =>
    CF19Main(out)

trait CF20T
  fun name(): String

class CF20C is CF20T
  fun name(): String => "C"

primitive CF20Run
  fun apply(out: _SyncOut) =>
    let x: (CF20T | None) = try _c()? then out.push("try-then-without-else-as-value", "then") end
    match x
    | let t: CF20T => out.push("try-then-without-else-as-value", t.name())
    end

  fun _c(): CF20C ? =>
    if false then error end
    CF20C

class CF21Main
  """
  The compiler adds an implicit `else None` to a `repeat` or `try ... then`
  without an `else`. The compiler includes `None` in the expression's type
  only when control can reach that branch.
  """
  var _cleanups: U32 = 0

  new create(out: _SyncOut) =>
    let passed =
      (_repeat(true, true) == 1)
        and (_repeat(false, true) == 0)
        and (_repeat_break_in_condition(true, true) == 1)
        and (_repeat_break_in_condition(false, true) == 0)
        and (_repeat_break_after_try(true, true) == 1)
        and (_repeat_break_after_try(false, true) == 0)
        and (_repeat_continue(3) is None)
        and (_repeat_continue(1) is U8(1))
        and (_try_value(5) == 6)
        and (_try_return(5) == 7)
        and (_try_as(U8(4)) is U8(4))
        and (_try_as(None) is None)
        and (_try_caught(true) == 9)
        and (_try_error_in_else(true) is None)
        and (_try_error_in_else(false) is U8(2))
        and (_try_in_loop(3) == 3)
        and (_try_value_not_used() == 8)
        and (_try_error_in_dead_code(true) == 1)
        and (_try_error_in_dead_code(false) == 2)

    if passed and (_cleanups == 15) then
      out.exit("unreached-implicit-else", 1)
    end

  fun _repeat(b: Bool, c: Bool): U8 =>
    let x: U8 =
      repeat
        match \exhaustive\ b
        | true => break U8(1)
        | false => return 0
        end
      until
        if c then continue else true end
      end
    x

  fun _repeat_break_in_condition(b: Bool, c: Bool): U8 =>
    let x: U8 =
      repeat
        match \exhaustive\ b
        | true => break U8(1)
        | false => return 0
        end
      until
        if c then continue else if b then break "no" else true end end
      end
    x

  fun ref _repeat_break_after_try(b: Bool, c: Bool): U8 =>
    let x: U8 =
      repeat
        try
          if b then break U8(1) else return 0 end
        then
          _cleanup()
        end
      until
        if c then continue else if b then break "no" else true end end
      end
    x

  fun _repeat_continue(n: U8): (U8 | None) =>
    repeat
      if n > 2 then continue end
      n
    until true end

  fun ref _try_value(n: U8): U8 =>
    let x: U8 = try n + 1 then _cleanup() end
    x

  fun ref _try_return(n: U8): U8 =>
    try return n + 2 then _cleanup() end

  fun ref _try_as(n: (U8 | None)): (U8 | None) =>
    try n as U8 then _cleanup() end

  fun ref _try_caught(b: Bool): U8 =>
    try
      try _fail(b)? else return 9 end
      return 8
    then
      _cleanup()
    end

  fun ref _try_error_in_else(b: Bool): (U8 | None) =>
    try
      try _fail(b)? else error end
      U8(2)
    then
      _cleanup()
    end

  fun ref _try_in_loop(n: U8): U8 =>
    var i: U8 = 0
    while i < n do
      try
        i = i + 1
        continue
      then
        _cleanup()
      end
    end
    i

  fun ref _try_value_not_used(): U8 =>
    var x: U8 = 0
    try x = 8 then _cleanup() end
    x

  fun ref _try_error_in_dead_code(b: Bool): U8 =>
    let x: U8 =
      try
        repeat
          if b then return 1 else break U8(2) end
        until
          _fail(true)?
          true
        end
      then
        _cleanup()
      end
    x

  fun ref _cleanup() =>
    _cleanups = _cleanups + 1

  fun _fail(b: Bool) ? =>
    if b then error end

primitive CF21Run
  fun apply(out: _SyncOut) =>
    CF21Main(out)

primitive _CF22Go
  fun apply(): Bool => true

primitive CF22Run
  fun apply(out: _SyncOut) =>
    let x: (U8 | U16 | U32) =
      while true do
        if _CF22Go() then break U8(1) end
        U16(2)
      else
        U32(3)
      end
    match x
    | let _: U8 => out.exit("while-break-union-accumulator", 1)
    | let _: U16 => out.exit("while-break-union-accumulator", 1)
    | let _: U32 => out.exit("while-break-union-accumulator", 1)
    end

primitive CF23Run
  fun apply(out: _SyncOut) =>
    let counter: USize = 0
    while counter > 0 do
      out.exit("while-else-trigger-else-clause", 10)
    else
      out.exit("while-else-trigger-else-clause", 20)
    end

primitive CF24Run
  fun apply(out: _SyncOut) =>
    var counter: USize = 5
    while counter > 0 do
      out.exit("while-else-trigger-while-body", 10)
      counter = counter - 1
    else
      out.exit("while-else-trigger-while-body", 20)
    end

class CF25Disposable
  new create() =>
    None

  fun foo() =>
    None

  fun dispose() =>
    None

primitive CF25Run
  fun apply(out: _SyncOut) =>
    let exit = with d = CF25Disposable do
      d.foo()
      I32(10)
    end
    out.exit("with-as-expression", exit)

class CF26Disposable
  let _out: _SyncOut
  var _exit_code: I32

  new create(out: _SyncOut) =>
    _out = out
    _exit_code = 0

  fun ref set_exit(code: I32) =>
    _exit_code = code

  fun ref dispose() =>
    _out.exit("with-error-from-function", _exit_code)

primitive CF26Run
  fun apply(out: _SyncOut) =>
    try
      with d = CF26Disposable(out) do
        d.set_exit(10)
        errors()?
      end
    end

  fun errors() ? =>
    error

class CF27Disposable
  let _out: _SyncOut
  var _exit_code: I32

  new create(out: _SyncOut) =>
    _out = out
    _exit_code = 0

  fun ref set_exit(code: I32) =>
    _exit_code = code

  fun ref dispose() =>
    _out.exit("with-error-in-block", _exit_code)

primitive CF27Run
  fun apply(out: _SyncOut) =>
    try
      with d = CF27Disposable(out) do
        d.set_exit(10)
        error
      end
    end

class CF28Disposable
  let _out: _SyncOut
  var _exit_code: I32

  new create(out: _SyncOut) =>
    _out = out
    _exit_code = 0

  fun ref set_exit(code: I32) =>
    _exit_code = code

  fun ref dispose() =>
    _out.exit("with-in-loop-with-break", _exit_code)

primitive CF28Run
  fun apply(out: _SyncOut) =>
    var counter: I32 = 0
    while true do
      counter = counter + 1
      with d = CF28Disposable(out) do
        d.set_exit(counter)
        if counter == 10 then
          break
        end
      end
    end

class CF29Disposable
  let _out: _SyncOut
  var _exit_code: I32

  new create(out: _SyncOut) =>
    _out = out
    _exit_code = 0

  fun ref set_exit(code: I32) =>
    _exit_code = code

  fun ref dispose() =>
    _out.exit("with-in-loop-with-continue", _exit_code)

primitive CF29Run
  fun apply(out: _SyncOut) =>
    var counter: I32 = 0
    while counter < 10 do
      counter = counter + 1
      with d = CF29Disposable(out) do
        d.set_exit(counter)
        continue
      end
    end

class CF30Tracker
  var disposed: I32 = 0

  new create() =>
    None

class CF30Disposable
  let _tracker: CF30Tracker

  new create(tracker: CF30Tracker) =>
    _tracker = tracker

  fun ref dispose() =>
    _tracker.disposed = _tracker.disposed + 1

primitive CF30P
  fun in_conditional(cond: Bool, tracker: CF30Tracker): I32 =>
    if cond then
      with d = CF30Disposable(tracker) do
        return 1
      end
    end
    20

  fun in_loop(cond: Bool, tracker: CF30Tracker): I32 =>
    while cond do
      with d = CF30Disposable(tracker) do
        return 2
      end
    end
    40

  fun every_path_returns(cond: Bool, tracker: CF30Tracker) =>
    with d = CF30Disposable(tracker) do
      if cond then return else return end
    end

primitive CF30Run
  fun apply(out: _SyncOut) =>
    let tracker = CF30Tracker
    let a = CF30P.in_conditional(true, tracker)
    let b = CF30P.in_loop(true, tracker)
    let c = CF30P.in_conditional(false, tracker)
    CF30P.every_path_returns(true, tracker)
    out.exit("with-return-at-block-end", a + b + c + (tracker.disposed * 10))

class CF31Disposable
  let _out: _SyncOut
  var _exit_code: I32

  new create(out: _SyncOut) =>
    _out = out
    _exit_code = 0

  fun ref set_exit(code: I32) =>
    _exit_code = code

  fun ref dispose() =>
    _out.exit("with-standard", _exit_code)

primitive CF31Run
  fun apply(out: _SyncOut) =>
    with d = CF31Disposable(out) do
      d.set_exit(10)
    end
