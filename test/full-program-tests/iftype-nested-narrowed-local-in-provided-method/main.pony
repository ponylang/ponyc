// In a trait's default method, a local or parameter declared before two
// nested iftypes, or a match capture of the narrowed type parameter, is used
// in the inner then branch. In the provider's copy of the method, its type
// there is an intersection with the narrowed constraints, which no
// declaration has. Code generation looks up that type in reach for each use:
// a `let`, a `var` read and assigned, a `match` operand, an element of a
// tuple parameter, a `let` where the trait gets a type parameter for one type
// parameter and a concrete type for the other, a `match` on a parameter whose
// argument is a tagged U8, and match captures, named and `_`, of the narrowed
// type. Each use narrows to a different trait, so no two uses have the same
// narrowed type, and reach adding one use's type does not add another's.
// Expects "1 2 three 4 5", then "u8 6 named", then "captured skipped".
trait val Bar
trait val Q1
trait val Q2
trait val Q3
  fun three(): String
trait val Q4
trait val Q5
trait val Q6
trait val Q7

class val Baz is (Bar & Q1 & Q2 & Q3 & Q4 & Q5 & Q6 & Q7)
  new val create() => None
  fun three(): String => "three"

trait Shared[A: Any val, B: Any val]
  fun b(): B

  fun with_let(): String =>
    let bb = b()
    iftype A <: Bar val then
      iftype B <: Q1 val then
        let pair = (bb, U8(1))
        pair._2.string()
      else
        "no"
      end
    else
      "no"
    end

  fun with_var(p: B): String =>
    var bb = b()
    iftype A <: Bar val then
      iftype B <: Q2 val then
        bb = p
        let pair = (bb, U8(2))
        pair._2.string()
      else
        "no"
      end
    else
      "no"
    end

  fun with_match(): String =>
    let bb = b()
    iftype A <: Bar val then
      iftype B <: Q3 val then
        match bb
        | let q: Q3 val => q.three()
        end
      else
        "no"
      end
    else
      "no"
    end

  fun with_tuple_param(p: (B, U8)): String =>
    iftype A <: Bar val then
      iftype B <: Q4 val then
        let element: Any val = p._1
        p._2.string()
      else
        "no"
      end
    else
      "no"
    end

  fun with_different_args(): String =>
    let bb = b()
    iftype A <: Bar val then
      iftype B <: Q5 val then
        let pair = (bb, U8(5))
        pair._2.string()
      else
        "no"
      end
    else
      "no"
    end

  fun with_capture(x: Any val): String =>
    iftype A <: Bar val then
      iftype B <: Q6 val then
        match x
        | let captured: B => "captured"
        else
          "no"
        end
      else
        "no"
      end
    else
      "no"
    end

  fun with_dontcare(x: Any val): String =>
    iftype A <: Bar val then
      iftype B <: Q7 val then
        match x
        | let _: B => "skipped"
        else
          "no"
        end
      else
        "no"
      end
    else
      "no"
    end

class SameArgs[T: Any val] is Shared[T, T]
  let _t: T
  new create(t: T) => _t = t
  fun b(): T => _t

class DifferentArgs[T: Any val] is Shared[T, Baz]
  new create() => None
  fun b(): Baz => Baz

trait ParamMatch[A: Any val, B: Any val]
  fun with_param(p: B): String =>
    iftype A <: Stringable val then
      iftype B <: Stringable val then
        match p
        | let u: U8 => "u8 " + u.string()
        | let s: Stringable val => s.string()
        end
      else
        "no"
      end
    else
      "no"
    end

class ParamMatcher[T: Any val] is ParamMatch[T, T]
  new create() => None

class val Named is Stringable
  new val create() => None
  fun string(): String iso^ => "named".clone()

actor Main
  new create(env: Env) =>
    let same = SameArgs[Baz](Baz)
    env.out.print(same.with_let() + " " + same.with_var(Baz) + " " +
      same.with_match() + " " + same.with_tuple_param((Baz, 4)) + " " +
      DifferentArgs[Baz].with_different_args())
    let matcher = ParamMatcher[(U8 | Named)]
    env.out.print(matcher.with_param(U8(6)) + " " + matcher.with_param(Named))
    env.out.print(same.with_capture(Baz) + " " + same.with_dontcare(Baz))
