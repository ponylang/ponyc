use @pony_exitcode[None](code: I32)

class Counter
  var n: U8 = 0

  fun ref next(): U8 =>
    n = n + 1
    n

actor Main
  new create(env: Env) =>
    let many = env.args.size() > 100
    var ok: U32 = 0

    let a: (Array[U8] val | Array[(U8 | None)] ref) =
      [object val fun f(): U8 => 1 end.f(); {(y: U8): U8 => y + 1 }(1)
        (let x: U8 = 2; x + 1); match U8(4) | let m: U8 => m end]
    match a
    | let v: Array[U8] val =>
      try
        if (v.size() == 4) and (v(0)? == 1) and (v(1)? == 2) and
          (v(2)? == 3) and (v(3)? == 4)
        then
          ok = ok + 1
        end
      end
    end

    let r: (U8 | None) = while true do
      let b: (Array[U8] val | Array[(U8 | None)] ref) =
        [if many then U8(2) else break 1 end]
      break 7
    end
    match r
    | let v: U8 if v == 1 => ok = ok + 2
    end

    // Each element runs one time.
    let c = Counter
    let d: (Array[U8] ref | Array[(U8 | None)] val) = [c.next(); c.next()]
    if c.n == 2 then ok = ok + 4 end

    @pony_exitcode(ok.i32())
