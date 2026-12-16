use @pony_exitcode[None](code: I32)

// A type argument makes the match type a tuple of unions. The capture and the
// value pattern would need the tuple in another layout, which the compiler
// can't make yet (ponylang/ponyc#7775), so those cases don't match.

class val Probe
  fun eq(that: ((U64, Bool) | (None, Bool))): Bool => true

actor Main
  new create(env: Env) =>
    let t: ((U64 | None), Bool) = (U64(7), true)
    @pony_exitcode(capture[((U64 | None), Bool)](t) +
      value[((U64 | None), Bool)](t, Probe))

  fun capture[A: Any val](x: A): I32 =>
    match x
    | let p: ((U64, Bool) | (None, Bool)) => 100
    else 1
    end

  fun value[A: Any val](x: A, k: Probe): I32 =>
    match x
    | k => 100
    else 2
    end
