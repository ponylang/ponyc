use @pony_exitcode[None](code: I32)

primitive _Bad
  fun apply(): U64 ? => error

class _Counted
  let _main: Main ref
  new create(main: Main ref) => _main = main
  fun ref dispose() => _main.disposed()

actor Main
  var _order: U64 = 0
  var _thens: U64 = 0
  var _disposes: U64 = 0

  new create(env: Env) =>
    // A break computes its value before the then clauses run, as a return
    // does. The `if` makes the then clause branch, so the value has to reach
    // the loop's result from the block the then clause ends in.
    let v = while true do
      try
        break note(1)
      then
        if _order > 0 then note(2) end
      end
      U64(0)
    else
      U64(0)
    end

    // When the value raises an error, the then clause runs once, on the
    // error path.
    var n: USize = 0
    while n < 1 do
      n = n + 1
      try
        break _Bad()?
      then
        _thens = _thens + 1
      end
    end

    // The same holds for the dispose call of a `with` block.
    n = 0
    while n < 1 do
      n = n + 1
      try
        with c = _Counted(this) do
          break _Bad()?
        end
      end
    end

    let ok = (_order == 12) and (v == 1) and (_thens == 1) and (_disposes == 1)
    @pony_exitcode(if ok then 1 else 2 end)

  fun ref disposed() =>
    _disposes = _disposes + 1

  fun ref note(n: U64): U64 =>
    _order = (_order * 10) + n
    n
