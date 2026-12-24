// Runs code in a branch of an iftype, or in a guarded method, that narrows A.
//
// In InTrait and the specialization methods, a literal uses a type parameter
// whose constraint names A.
//
// In InClass, no_capability and guarded, a C trn meets the condition, which
// leaves no capability for A. A keeps its trn.
trait T

class C is T
  new trn create() => None
  fun box name(): String => "c"

class H[X: Any #any]
  let x: X
  new create(x': X) => x = consume x'

class HA[X: C #any]
  fun tag name(): String => "ha"

trait InTrait[A: C #any, B: HA[A] ref]
  fun literals(b: B, out: OutStream) =>
    iftype A <: C box then
      let returns_b = {(x: B): B => x}
      out.print(returns_b(b).name())
      let bare = @{(x: B): B => x}
      out.print("bare " + bare(b).name())
      let object_literal = object fun name(x: B): String => x.name() end
      out.print({ref()(object_literal, b): String => object_literal.name(b)}())
    else
      out.print("else")
    end

class K[X: C #any, Y: HA[X] ref] is InTrait[X, Y]

class InClass[A: C trn]
  let _x: A
  new create(x: A) => _x = consume x
  fun field(out: OutStream) =>
    iftype A! <: (C box & T #read) then
      out.print("field " + _x.name())
      out.print("created " + A.create().name())
    else
      out.print("else")
    end

primitive P
  fun specialization[A: C #any, B: HA[A] ref, D: Any val](out: OutStream) =>
    iftype A <: C box then
      let l = object
        fun which(): String iftype D <: U8 => "U8"
        fun which(): String => "not U8"
        fun which_b(): String iftype B <: HA[C box] ref => "C box"
        fun which_b(): String => "not C box"
      end
      out.print(l.which() + ", " + l.which_b())
    else
      out.print("else")
    end

  // A C trn and a C box take this branch, and a C ref doesn't.
  fun specialization_on_a[A: C #any, B: HA[A] ref](out: OutStream) =>
    iftype A! <: C box then
      let l = object
        fun which_a(): String iftype A <: C trn => "C trn"
        fun which_a(): String => "not C trn"
        fun which_b(): String iftype B <: HA[C trn] ref => "C trn"
        fun which_b(): String => "not C trn"
        fun uses(x: H[A], y: B) => None
      end
      out.print(l.which_a() + ", " + l.which_b())
    else
      out.print("else")
    end

  fun no_capability[A: C trn](a: A, b: H[A], out: OutStream) =>
    iftype A! <: (C box & T #read) then
      let f = {(x: A!): A! => x}
      out.print("trn " + f(a).name())
      let g = {(x: H[A]): H[A] => x}
      out.print("trn in a class " + g(b).x.name())
      let l = object
        fun which_a(): String iftype A <: C trn => "C trn"
        fun which_a(): String => "not C trn"
        fun uses(x: H[A]) => None
      end
      out.print(l.which_a())
    else
      out.print("else")
    end

  fun guarded[A: C trn, Z: T #read](a: A, out: OutStream) =>
    out.print("default")
  fun guarded[A: C trn, Z: T #read](a: A, out: OutStream)
    iftype A! <: (C box & Z)
  =>
    let f = {(x: A!): A! => x}
    out.print("guarded " + f(a).name())
    let l = object
      fun which_a(): String iftype A <: C trn => "C trn"
      fun which_a(): String => "not C trn"
      fun uses(x: H[A]) => None
    end
    out.print(l.which_a())
    out.print("partial application " + a~name()())
    let y: A = consume a
    out.print("moved " + y.name())

actor Main
  new create(env: Env) =>
    K[C box, HA[C box] ref].literals(HA[C box], env.out)
    K[C val, HA[C val] ref].literals(HA[C val], env.out)
    P.specialization[C box, HA[C box] ref, U8](env.out)
    P.specialization[C box, HA[C box] ref, String](env.out)
    P.specialization_on_a[C trn, HA[C trn] ref](env.out)
    P.specialization_on_a[C box, HA[C box] ref](env.out)
    P.specialization_on_a[C ref, HA[C ref] ref](env.out)
    P.no_capability[C trn](
      recover trn C end, H[C trn](recover trn C end), env.out)
    P.guarded[C trn, T box](recover trn C end, env.out)
    InClass[C trn](recover trn C end).field(env.out)
