use @pony_exitcode[None](code: I32)

// A type argument makes the match type a tuple of unions. The capture and the
// value pattern have a union of tuples, and the value matches one of them with
// its elements. They get the tuple as that member, in its layout.

class val Probe
  fun eq(that: ((U64, Bool) | (None, Bool))): Bool =>
    match that
    | (let n: U64, let b: Bool) => (n == 7) and b
    | (None, let b: Bool) => not b
    end

actor Main
  new create(env: Env) =>
    let number: ((U64 | None), Bool) = (U64(7), true)
    let none: ((U64 | None), Bool) = (None, false)
    @pony_exitcode(
      capture[((U64 | None), Bool)](number) +
      capture[((U64 | None), Bool)](none) +
      value[((U64 | None), Bool)](number, Probe, 100) +
      value[((U64 | None), Bool)](none, Probe, 50))

  fun capture[A: Any val](x: A): I32 =>
    match x
    | let p: ((U64, Bool) | (None, Bool)) =>
      match p
      | (let n: U64, true) => n.i32()
      | (None, false) => 20
      else 0
      end
    else 0
    end

  fun value[A: Any val](x: A, k: Probe, code: I32): I32 =>
    match x
    | k => code
    else 0
    end
