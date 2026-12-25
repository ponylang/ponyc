"""
`(Small & Large)` has every method of `Sizes`, but neither trait has them all.
`Small` has the specialization for `U32`, and `Large` has the one for `U64`.
`IntSizes` has one specialization for both.
"""
interface val Sizes
  fun size[X: Any val](x: X): U8 iftype X <: U32
  fun size[X: Any val](x: X): U8 iftype X <: U64
  fun size[X: Any val](x: X): (U8 | None)
  fun name(): String

interface val IntSizes
  fun size[X: Any val](x: X): U8 iftype X <: U32 or X <: U64
  fun size[X: Any val](x: X): (U8 | None)
  fun name(): String

trait val Small
  fun size[X: Any val](x: X): U8 iftype X <: U32
  fun size[X: Any val](x: X): (U8 | None)
  fun name(): String

trait val Large
  fun size[X: Any val](x: X): U8 iftype X <: U64
  fun size[X: Any val](x: X): (U8 | None)

primitive Both is (Small & Large)
  fun size[X: Any val](x: X): U8 iftype X <: U32 => 4
  fun size[X: Any val](x: X): U8 iftype X <: U64 => 8
  fun size[X: Any val](x: X): (U8 | None) => None
  fun name(): String => "both"

actor Main
  new create(env: Env) =>
    show(env, small_first(Both))
    show(env, large_first(Both))
    show(env, bounded[(Small & Large)](Both))
    show(env, one_guard(Both))

  fun small_first(b: (Small & Large)): Sizes => b

  fun large_first(b: (Large & Small)): Sizes => b

  fun one_guard(b: (Small & Large)): IntSizes => b

  fun bounded[T: (Large & Small)](t: T): Sizes => t

  fun show(env: Env, s: (Sizes | IntSizes)) =>
    env.out.print(
      s.name() + " " + text(s.size[U32](0)) + " " + text(s.size[U64](0)) +
      " " + text(s.size[String]("")))

  fun text(size: (U8 | None)): String =>
    match size
    | let u: U8 => u.string()
    | None => "none"
    end
