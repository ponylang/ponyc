class N002G[A: Any val]
  fun f(x: A): String =>
    var v: A = x
    iftype A <: Stringable val then v = x; v.string() else "other" end
primitive N002Run
  fun apply(env: Env) => _P(env,
    "narrowing-assign-to-type-param-local-inside-iftype",
    N002G[U8].f(U8(4)))

trait N003Foo[A: Any val]
  fun f(): String =>
    var i: USize = 0
    let r = while i < 3 do
      i = i + 1
      iftype A <: U8 then break U32(7) else "x" end
      "y"
    else
      "z"
    end
    r.string()
class N003Bar is N003Foo[String]
primitive N003Run
  fun apply(env: Env) => _P(env,
    "narrowing-break-with-value-in-dead-iftype-branch",
    N003Bar.f())

class N004Box1
  new iso create() => None
trait N004Foo[A: Any val]
  fun f(): String =>
    let b: N004Box1 iso = N004Box1
    iftype A <: U8 then let c: N004Box1 iso = consume b else None end
    "ok"
class N004Bar is N004Foo[String]
primitive N004Run
  fun apply(env: Env) => _P(env,
    "narrowing-consume-in-dead-iftype-branch",
    N004Bar.f())

trait N022Foo[A: Any val]
  fun mk(): (U8 | String)
  fun f(): String =>
    let x = iftype A <: U8 then mk() else 1 end
    x.string()
class N022C is N022Foo[String]
  new create() => None
  fun mk(): (U8 | String) => "s"
primitive N022Run
  fun apply(env: Env) => _P(env,
    "narrowing-else-literal-joined-with-union-in-inherited-method",
    N022C.f())

trait N023Foo[A]
  fun f(): String =>
    let x = iftype A <: U8 then U32(2) else 1 end
    x.string()

class N023Bar is N023Foo[String]

primitive N023Run
  fun apply(env: Env) =>
    _P(env,
      "narrowing-else-literal-typed-by-then-branch-inherited",
      N023Bar.f())

trait N024Foo[A]
  fun f(): String =>
    let x = iftype A <: U8 then U32(2) else 1 end
    (x - 2).string()
class N024Bar is N024Foo[String]
primitive N024Run
  fun apply(env: Env) =>
    _P(env,
      "narrowing-else-literal-typed-by-then-branch-underflows-inherited",
      N024Bar.f())

class N025G[A]
  new create() => None
  fun f(): String =>
    let x = iftype A <: U8 then U8(2) else 255 end
    (x + 1).string()
primitive N025Run
  fun apply(env: Env) => _P(env,
    "narrowing-else-literal-typed-by-then-branch-wraps-generic-class",
    N025G[String].f())

trait N026Foo[A]
  fun f(): String =>
    let x = iftype A <: U8 then U8(2) else 255 end
    (x + 1).string()
class N026Bar is N026Foo[String]
primitive N026Run
  fun apply(env: Env) => _P(env,
    "narrowing-else-literal-typed-by-then-branch-wraps-inherited",
    N026Bar.f())

class N027G[A: Any val]
  new create() => None
  fun f(): U8 ? =>
    iftype A <: U8 then error else 0 end
primitive N027Run
  fun apply(env: Env) => try _P(env,
    "narrowing-error-in-iftype-branch-that-cannot-run-generic-class",
    N027G[String].f()?.string()) end

trait N028Foo[A: Any val]
  fun f(): U8 ? =>
    iftype A <: U8 then error else 0 end
class N028Bar is N028Foo[String]
primitive N028Run
  fun apply(env: Env) => try _P(env,
    "narrowing-error-in-iftype-branch-that-cannot-run-inherited",
    N028Bar.f()?.string()) end

trait N029Foo[A: Any val]
  fun f(x: A): U8 =>
    let y: U8 = iftype A <: U8 then x else 7 end
    y + 1
class N029Bar is N029Foo[String]
  new create() => None
primitive N029Run
  fun apply(env: Env) => _P(env,
    "narrowing-false-iftype-branch-with-literal-else-assigned-accepted",
    N029Bar.f("s").string())

trait N030Foo[A: Any val]
  fun f(x: A): U8 =>
    iftype A <: U8 then x else 7 end
class N030Bar is N030Foo[String]
  new create() => None
primitive N030Run
  fun apply(env: Env) => _P(env,
    "narrowing-false-iftype-branch-with-literal-else-body-accepted",
    N030Bar.f("s").string())

trait N031Foo[A: Any val]
  fun f(x: A): U8 =>
    iftype A <: U8 then x else U8(7) end
class N031Bar is N031Foo[String]
  new create() => None
primitive N031Run
  fun apply(env: Env) => _P(env,
    "narrowing-false-iftype-branch-with-typed-else-accepted",
    N031Bar.f("s").string())

trait N040T[A: Any val]
  fun n(): String => "n"
  fun m(): String => iftype A <: Stringable val then (object val is N040T[Array[A] val] end).n() else "other" end
class N040Q[B: Any val]
  new create() => None
  fun make(): N040T[(B | None)] val => object val is N040T[(B | None)] end
primitive N040Run
  fun apply(env: Env) =>
    _P(env,
      "narrowing-growing-literal-in-branch-that-cannot-run-not-built",
      N040Q[U8].make().m())
    _P(env,
      "narrowing-growing-literal-in-branch-that-cannot-run-not-built",
      N040Q[Array[U8] val].make().m())

trait N042Foo[A: Any val]
  fun id(x: A): A =>
    iftype A <: Stringable val then x else x end
class N042Bar is N042Foo[Array[U8] val]
  new create() => None
primitive N042Run
  fun apply(env: Env) => _P(env,
    "narrowing-iftype-both-branches-return-type-param-value",
    N042Bar.id([as U8: 1]).size().string())

interface box N061Named
  fun name(): String
trait N061Foo[A: Any val]
  fun f(a: A): String =>
    iftype A <: N061Named box then "then"
    else
      let s: Stringable box = object is Stringable
        let _a: A = a
        fun string(): String iso^ => "else".clone()
      end
      s.string()
    end
primitive N061P is N061Named
  fun name(): String => "P"
class N061C is N061Foo[N061P]
  new create() => None
primitive N061Run
  fun apply(env: Env) => _P(env,
    "narrowing-iftype-capability-decides-else-branch-runs",
    N061C.f(N061P))

interface N062Named
  fun name(): String

trait N062Foo[A: Any #read]
  fun f(a: A): String =>
    iftype A <: N062Named #read then
      let s: Stringable box = object is Stringable
        let _a: A = a
        fun string(): String iso^ => "then".clone()
      end
      s.string()
    else
      "else"
    end

class N062D is N062Named
  new create() => None
  fun name(): String => "D"

class N062C is N062Foo[N062D ref]
  new create() => None

primitive N062Run
  fun apply(env: Env) =>
    _P(env,
      "narrowing-iftype-capability-decides-then-branch-runs",
      N062C.f(N062D))

trait N063Foo[A: Any val]
  fun mk(): A
  fun f(): String => iftype A <: Stringable val then mk().string() else "other" end
  fun w(): N063Foo[(Array[A] val | None)] val => object val is N063Foo[(Array[A] val | None)] fun mk(): (Array[A] val | None) => None end
primitive N063Run
  fun apply(env: Env) =>
    let o = object val is N063Foo[U8] fun mk(): U8 => 3 end
    _P(env,
      "narrowing-iftype-decided-per-level-of-growing-trait-literal",
      o.f() + " " + o.w().f() + " " + o.w().w().f())

class N064G[A: Any val]
  new create() => None
  fun f(): String =>
    iftype A <: U8 then
      None
    else
      return "other"
    end
    "u8"
primitive N064Run
  fun apply(env: Env) => _P(env,
    "narrowing-iftype-else-returns-early-generic-class",
    N064G[String].f())

primitive N065P
trait N065Foo[A: Any val]
  fun mk(): A
  fun f[B: Any val](b: B): String =>
    iftype A <: Stringable val then mk().string()
    elseif B <: Stringable val then "b"
    else "other" end
class N065Baz is N065Foo[(N065P | None)]
  new create() => None
  fun mk(): N065P => N065P
primitive N065Run
  fun apply(env: Env) => _P(env,
    "narrowing-iftype-elseif-on-method-type-parameter",
    N065Baz.f[U8](1)); _P(env,
    "narrowing-iftype-elseif-on-method-type-parameter",
    N065Baz.f[N065P](N065P))

primitive N066P
trait N066Foo[A: Any val]
  fun mk(): A
  fun f(): String => iftype A <: Stringable val then mk().string() else "other" end
  fun w(): N066Foo[(A | None)] val => object val is N066Foo[(A | None)] fun mk(): (A | None) => None end
class N066Baz is N066Foo[(N066P | None)]
  new create() => None
  fun mk(): N066P => N066P
primitive N066Run
  fun apply(env: Env) => _P(env,
    "narrowing-iftype-false-at-every-trait-literal-depth",
    N066Baz.w().f() + " " + N066Baz.w().w().f() + " " + N066Baz.w().w().w().f())

primitive N067P
trait N067Foo[A: Any val]
  fun mk(): A
  fun f(): String => iftype A <: Stringable val then mk().string() else "other" end
  fun w(): N067Foo[(A | None)] val => object val is N067Foo[(A | None)] fun mk(): (A | None) => None end
primitive N067Run
  fun apply(env: Env) =>
    let o = object val is N067Foo[(N067P | None)] fun mk(): (N067P | None) => N067P end
    _P(env,
      "narrowing-iftype-false-for-union-at-every-literal-level",
      o.f() + " " + o.w().f() + " " + o.w().w().f())

interface N068HasFoo
  fun foo(): String
trait N068Foo[A: Any val]
  fun mk(): A
  fun f(): String => iftype A <: N068HasFoo val then mk().foo() else "other" end
  fun w(): N068Foo[(A | None)] val => object val is N068Foo[(A | None)] fun mk(): None => None end
class val N068C is N068Foo[U8]
  new val create() => None
  fun mk(): U8 => 1
primitive N068Run
  fun apply(env: Env) => _P(env,
    "narrowing-iftype-false-for-union-type-argument-in-trait-literal",
    N068C.w().f() + " " + N068C.w().w().f())

interface val N069Get[A: Any val]
  fun get(): A
interface val N069Marker

class val N069V[A: Any val] is N069Get[A]
  let _v: A
  new val create(v: A) => _v = v
  fun get(): A => _v

class N069Q[A: Any val]
  let _b: (N069Get[A] & N069Marker)
  new create(b: (N069Get[A] & N069Marker)) => _b = b
  fun mk(): (N069Get[A] & N069Marker) => _b
  fun f(): String =>
    iftype A <: Stringable val then mk().get().string() else "other" end

primitive N069Run
  fun apply(env: Env) =>
    _P(env,
      "narrowing-iftype-generic-class-intersection-control",
      N069Q[(U8 | None)](N069V[(U8 | None)](U8(7))).f())
    _P(env,
      "narrowing-iftype-generic-class-intersection-control",
      N069Q[(Array[U8] val | None)](
      N069V[(Array[U8] val | None)]([as U8: 1])).f())

primitive N070P
class N070G[A: Any val]
  let _mk: {(): A} val
  new create(mk': {(): A} val) => _mk = mk'
  fun f(): String =>
    let m = _mk()
    iftype A <: Stringable val then m.string() else "other" end
primitive N070Run
  fun apply(env: Env) =>
    _P(env,
      "narrowing-iftype-generic-class-union-not-stringable-control",
      N070G[(N070P | None)]({(): (N070P | None) => N070P}).f())
    _P(env,
      "narrowing-iftype-generic-class-union-not-stringable-control",
      N070G[U8]({(): U8 => 5}).f())

trait N071Tr[X: Any val]
  fun g(x: X): String =>
    iftype X <: Stringable val then
      x.string()
    else "no" end
trait N071W
  fun make[Y: Any val](): N071Tr[Y] val => object is N071Tr[Y] end
primitive N071P is N071W
primitive N071Run
  fun apply(env: Env) =>
    _P(env,
      "narrowing-iftype-in-default-inherited-by-trait-literal",
      N071P.make[U32]().g(9))
    _P(env,
      "narrowing-iftype-in-default-inherited-by-trait-literal",
      N071P.make[None]().g(None))

primitive N072Show
  fun apply(s: Stringable val): String => s.string()
trait N072Foo[A: Any val]
  fun mk(): A
  fun f(): String =>
    iftype A <: Stringable val then N072Show(mk()) else "other" end

class N072Q[B2: Any val] is N072Foo[B2]
  let _b: B2
  new create(b: B2) => _b = b
  fun mk(): B2 => _b

primitive N072Run
  fun apply(env: Env) =>
    _P(env,
      "narrowing-iftype-in-generic-class-passes-to-call",
      N072Q[U8](7).f())
    _P(env,
      "narrowing-iftype-in-generic-class-passes-to-call",
      N072Q[Array[U8] val]([as U8: 1]).f())

trait N073Foo[A: Any val]
  fun mk(): A
  fun f(): String =>
    iftype A <: Stringable val then
      let s: Stringable val = mk()
      s.string()
    else "other" end
class N073Q[B2: Any val]
  let _b: B2
  new create(b: B2) => _b = b
  fun make(): N073Foo[(B2 | None)] =>
    let b = _b
    object is N073Foo[(B2 | None)] fun mk(): B2 => b end
primitive N073Run
  fun apply(env: Env) =>
    _P(env,
      "narrowing-iftype-in-generic-object-literal-assigns-to-local",
      N073Q[U8](7).make().f())
    _P(env,
      "narrowing-iftype-in-generic-object-literal-assigns-to-local",
      N073Q[Array[U8] val]([as U8: 1]).make().f())

primitive N074Show
  fun apply(s: Stringable val): String => s.string()
trait N074Foo[A: Any val]
  fun mk(): A
  fun f(): String =>
    iftype A <: Stringable val then N074Show(mk()) else "other" end
class N074Q[B2: Any val]
  let _b: B2
  new create(b: B2) => _b = b
  fun make(): N074Foo[(B2 | None)] =>
    let b = _b
    object is N074Foo[(B2 | None)] fun mk(): B2 => b end
primitive N074Run
  fun apply(env: Env) =>
    _P(env,
      "narrowing-iftype-in-generic-object-literal-passes-to-call",
      N074Q[U8](7).make().f())
    _P(env,
      "narrowing-iftype-in-generic-object-literal-passes-to-call",
      N074Q[Array[U8] val]([as U8: 1]).make().f())

trait N075Foo[A: Any val]
  fun mk(): A
  fun f(): String => iftype A <: Stringable val then mk().string() else "other" end
  fun w(): N075Foo[(A | None)] val => object val is N075Foo[(A | None)] fun mk(): (A | None) => None end
class val N075Baz is N075Foo[U8]
  new val create() => None
  fun mk(): U8 => 3
primitive N075Run
  fun apply(env: Env) => _P(env,
    "narrowing-iftype-in-trait-literal-with-union-type-argument",
    N075Baz.f() + " " + N075Baz.w().f() + " " + N075Baz.w().w().f())

class N076G[A]
  new create() => None
  fun f(a: A): U8 =>
    try
      iftype A <: U8 then
        [as U8: 1](0)?
      else
        0
      end
    else
      7
    end
primitive N076Run
  fun apply(env: Env) => _P(env,
    "narrowing-iftype-in-try-generic-class",
    N076G[String].f("x").string())

trait N077Foo[A]
  fun f(a: A): U8 =>
    try
      iftype A <: U8 then
        [as U8: 1](0)?
      else
        0
      end
    else
      7
    end

class N077Bar is N077Foo[String]

primitive N077Run
  fun apply(env: Env) =>
    _P(env,
      "narrowing-iftype-in-try-inherited",
      N077Bar.f("x").string())

interface val N078Get[A: Any val]
  fun get(): A
interface val N078Marker
primitive N078P
class val N078V[A: Any val] is N078Get[A]
  let _v: A
  new val create(v: A) => _v = v
  fun get(): A => _v
class N078G[A: Any val]
  fun f(v: (N078Get[A] & N078Marker)): String =>
    let g = {()(v): String =>
      iftype A <: Stringable val then v.get().string() else "other" end } val
    g()
primitive N078Run
  fun apply(env: Env) =>
    _P(env,
      "narrowing-iftype-inside-lambda-capturing-intersection-value",
      N078G[N078P].f(N078V[N078P](N078P)))
    _P(env,
      "narrowing-iftype-inside-lambda-capturing-intersection-value",
      N078G[U8].f(N078V[U8](5)))

primitive N079Show
  fun apply[T: Any val](t: T): String =>
    iftype T <: U8 then "exact" else "wide" end
class N079Bar[A: Any val]
  new create() => None
  fun f(a: A): String =>
    let x = iftype A <: U8 then a else U8(5) end
    N079Show(x)
primitive N079Run
  fun apply(env: Env) => _P(env,
    "narrowing-iftype-join-in-generic-class-is-narrowed-type",
    N079Bar[String].f("s"))

primitive N080Show
  fun apply[T: Any val](t: T): String =>
    iftype T <: U8 then "exact" else "wide" end
trait N080Foo[A: Any val]
  fun f(a: A): String =>
    let x = iftype A <: U8 then a else U8(5) end
    N080Show(x)
class N080Bar is N080Foo[String]
  new create() => None
primitive N080Run
  fun apply(env: Env) => _P(env,
    "narrowing-iftype-join-in-inherited-body-is-narrowed-type",
    N080Bar.f("s"))

trait N081T[A: Any val]
  fun s(a: A): String => iftype A <: Stringable val then a.string() else "?" end
  fun m(): N081T[(A | None)] val => object val is N081T[(A | None)] end
class val N081C is N081T[U8]
  new val create() => None
primitive N081Run
  fun apply(env: Env) =>
    _P(env,
      "narrowing-iftype-member-call-in-trait-literal-with-union-argument",
      N081C.s(3) + " " + N081C.m().s(None) + " " + N081C.m().m().s(None))

class val N082W[X: Any val] is Stringable
  let x: X
  new val create(x': X) => x = x'
  fun string(): String iso^ => "w".clone()
trait N082T[A: Any val]
  fun s(a: A): String => iftype A <: Stringable val then a.string() else "?" end
  fun m(): N082T[N082W[A]] val => object val is N082T[N082W[A]] end
  fun w(a: A): N082W[A] => N082W[A](a)
class val N082C is N082T[U8]
  new val create() => None
primitive N082Run
  fun apply(env: Env) =>
    _P(env,
      "narrowing-iftype-member-call-in-trait-literal-with-wrapper-argument",
      N082C.s(3) + " " + N082C.m().s(N082C.w(3)) + " " + N082C.m().m().s(N082W[N082W[U8]](N082W[U8](3))))

interface val N083Selfy[S]
  fun val me(): S
trait N083Foo[A: N083Selfy[A] val]
  fun f(x: A): String =>
    let y = x.me()
    iftype A <: Stringable val then y.string() else "other" end
class val N083D is N083Selfy[N083D]
  new val create() => None
  fun val me(): N083D => this
class val N083E is (N083Selfy[N083E] & Stringable)
  new val create() => None
  fun val me(): N083E => this
  fun string(): String iso^ => "E".clone()
class N083Bar is N083Foo[N083D]
  new create() => None
class N083Baz is N083Foo[N083E]
  new create() => None
primitive N083Run
  fun apply(env: Env) => _P(env,
    "narrowing-iftype-on-f-bounded-type-parameter",
    N083Bar.f(N083D) + N083Baz.f(N083E))

primitive N084Show
  fun apply(s: Stringable val): String => s.string()
trait N084Foo[A: Any val]
  fun mk(): A
  fun f(): String =>
    iftype A <: Stringable val then N084Show(mk()) else "other" end

class N084Q[B2: Any val] is N084Foo[(B2 | None)]
  let _b: B2
  new create(b: B2) => _b = b
  fun mk(): B2 => _b

primitive N084Run
  fun apply(env: Env) =>
    _P(env,
      "narrowing-iftype-on-generic-class-argument-passes-value",
      N084Q[U8](7).f())
    _P(env,
      "narrowing-iftype-on-generic-class-argument-passes-value",
      N084Q[Array[U8] val]([as U8: 1]).f())

trait N085Foo[A: Any val, B: Any val]
  fun f(a: A, b: B): B =>
    iftype A <: Array[B] val then try a(0)? else b end else b end
class N085Q[B2: Any val] is N085Foo[Array[U8] val, B2]
  new create() => None
primitive N085Run
  fun apply(env: Env) =>
    _P(env,
      "narrowing-iftype-on-generic-class-parameter-falls-back",
      N085Q[U8].f([as U8: 9], 1).string())
    _P(env,
      "narrowing-iftype-on-generic-class-parameter-falls-back",
      N085Q[String].f([as U8: 9], "s"))

trait N086Foo[A: Any val, B: Any val]
  fun f(x: A): (B | None) =>
    iftype A <: Array[B] val then
      try x(0)? else None end
    else None end
class N086Q[B2: Any val] is N086Foo[Array[U8] val, B2]
  new create() => None
primitive N086Run
  fun apply(env: Env) =>
    match N086Q[U8].f([as U8: 5]) | let u: U8 => _P(env,
      "narrowing-iftype-on-generic-class-parameter-returns-element",
      u.string()) else _P(env,
      "narrowing-iftype-on-generic-class-parameter-returns-element",
      "none") end
    match N086Q[String].f([as U8: 5]) | let s: String => _P(env,
      "narrowing-iftype-on-generic-class-parameter-returns-element",
      s) else _P(env,
      "narrowing-iftype-on-generic-class-parameter-returns-element",
      "none") end

trait N087Foo[A: Any val]
  fun mk(): A
  fun f(): String =>
    let v = mk()
    iftype A <: Stringable val then v.string() else "other" end
class N087Bar is N087Foo[U8]
  fun mk(): U8 => 3
class N087Baz is N087Foo[Array[U8] val]
  fun mk(): Array[U8] val => [as U8: 1]
primitive N087Run
  fun apply(env: Env) => _P(env,
    "narrowing-iftype-on-local-bound-before-branch",
    N087Bar.f()); _P(env,
    "narrowing-iftype-on-local-bound-before-branch",
    N087Baz.f())

trait N088Foo[A: Any val, B: Any val]
  fun f(a: A, b: B): B =>
    iftype A <: Array[B] val then try a(0)? else b end else b end
class N088Q[B2: Any val]
  new create() => None
  fun make(): N088Foo[Array[U8] val, B2] val => object val is N088Foo[Array[U8] val, B2] end
primitive N088Run
  fun apply(env: Env) =>
    _P(env,
      "narrowing-iftype-on-object-literal-type-args-falls-back",
      N088Q[U8].make().f([as U8: 9], 1).string())
    _P(env,
      "narrowing-iftype-on-object-literal-type-args-falls-back",
      N088Q[String].make().f([as U8: 9], "s"))

trait N089Foo[A: Any val, B: Any val]
  fun f(x: A): (B | None) =>
    iftype A <: Array[B] val then
      try x(0)? else None end
    else None end
class N089Q[B2: Any val]
  new create() => None
  fun make(): N089Foo[Array[U8] val, B2] val => object is N089Foo[Array[U8] val, B2] end
primitive N089Run
  fun apply(env: Env) =>
    match N089Q[U8].make().f([as U8: 5]) | let u: U8 => _P(env,
      "narrowing-iftype-on-object-literal-type-args-join-result",
      u.string()) else _P(env,
      "narrowing-iftype-on-object-literal-type-args-join-result",
      "none") end
    match N089Q[String].make().f([as U8: 5]) | let s: String => _P(env,
      "narrowing-iftype-on-object-literal-type-args-join-result",
      s) else _P(env,
      "narrowing-iftype-on-object-literal-type-args-join-result",
      "none") end

trait N090T[A: Any val]
  fun n(): String => "n"
  fun m(): N090T[A] val =>
    iftype A <: U8 then
      object val is N090T[A] fun n(): String => "u8" end
    else
      object val is N090T[A] fun n(): String => "other" end
    end
class N090C is N090T[String]
class N090D is N090T[U8]
primitive N090Run
  fun apply(env: Env) =>
    _P(env,
      "narrowing-iftype-picks-trait-literal-per-provider",
      N090C.m().n() + " " + N090C.m().m().n() + " " + N090D.m().n() + " " + N090D.m().m().n())

class N091Bar
  var n: U8 = 0
  new create() => None
  fun ref mutate(): U8 => n = n + 1; n
trait N091T[A: N091Bar #read]
  fun f(a: A): String =>
    iftype A <: N091Bar ref then a.mutate().string() else "other" end
class N091C is N091T[N091Bar val]
  new create() => None
primitive N091Run
  fun apply(env: Env) => _P(env,
    "narrowing-iftype-ref-branch-cannot-run-for-val-argument",
    N091C.f(recover val N091Bar end))

primitive N092P
primitive N092Show
  fun apply[T: Stringable val](t: T): String => t.string()
trait N092Foo[A: Any val]
  fun f(x: A): String =>
    let v = iftype A <: Stringable val then x else "s" end
    N092Show(v)
class N092C is N092Foo[N092P]
  new create() => None
primitive N092Run
  fun apply(env: Env) => _P(env,
    "narrowing-iftype-result-as-inferred-type-argument",
    N092C.f(N092P))

primitive N093P
trait N093Foo[A: Any val]
  fun f(x: A): String =>
    let v = iftype A <: Stringable val then x else "s" end
    let w: Stringable val = v
    w.string()
class N093C is N093Foo[N093P]
  new create() => None
primitive N093Run
  fun apply(env: Env) => _P(env,
    "narrowing-iftype-result-assigned-outside-branch-accepted",
    N093C.f(N093P))

primitive N094P
  fun string(): String iso^ => "P".clone()
trait N094Foo[A: Any val]
  fun mk(): A
  fun f(): String =>
    iftype A <: Stringable val then mk().string() else "other" end
class N094Baz is N094Foo[N094P]
  new create() => None
  fun mk(): N094P => N094P
class N094Qux is N094Foo[(N094P | U8)]
  new create() => None
  fun mk(): U8 => 4
primitive N094Run
  fun apply(env: Env) => _P(env,
    "narrowing-iftype-taken-for-union-type-argument-narrower-result",
    N094Baz.f()); _P(env,
    "narrowing-iftype-taken-for-union-type-argument-narrower-result",
    N094Qux.f())

interface val N095HasU
  fun f(): U8
interface val N095HasS
  fun f(): String
trait N095Foo[A: N095HasU val]
  fun g(x: A): USize =>
    iftype A <: N095HasS val then
      let y: N095HasS = x
      y.f().size()
    else
      0
    end
class val N095X1
  new val create() => None
  fun f(): U8 => 3
class N095Q is N095Foo[N095X1]
  new create() => None
primitive N095Run
  fun apply(env: Env) => _P(env,
    "narrowing-iftype-to-unrelated-interface-takes-else",
    N095Q.g(N095X1).string())

trait N096Foo[A: Any val, B: Any val]
  fun f(x: A): String =>
    iftype A <: Array[B] val then x.size().string() else "else" end
class N096Q[B2: Any val] is N096Foo[Array[U8] val, B2]
  new create() => None
class N096R[B2: Any val] is N096Foo[String, B2]
  new create() => None
primitive N096Run
  fun apply(env: Env) =>
    _P(env,
      "narrowing-inherited-iftype-calls-member-found-by-narrowing",
      N096Q[U8].f([1;2]))
    _P(env,
      "narrowing-inherited-iftype-calls-member-found-by-narrowing",
      N096Q[String].f([1;2]))

trait N097Foo[A: Any val, B: Any val]
  fun f(): String =>
    iftype A <: Array[B] val then "then" else "else" end

class N097Q[B2: Any val] is N097Foo[Array[U8] val, B2]
  new create() => None

primitive N097Run
  fun apply(env: Env) =>
    _P(env,
      "narrowing-inherited-iftype-depends-on-class-type-param",
      N097Q[U8].f())
    _P(env,
      "narrowing-inherited-iftype-depends-on-class-type-param",
      N097Q[String].f())

trait N098Foo[A: Any val, B: Any val]
  fun f(): String =>
    iftype (A, B) <: (U8, String) then "both" else "no" end
class N098Bar is N098Foo[U8, String]
class N098Baz is N098Foo[U8, U8]
primitive N098Run
  fun apply(env: Env) => _P(env,
    "narrowing-inherited-iftype-on-tuple-of-type-params",
    N098Bar.f()); _P(env,
    "narrowing-inherited-iftype-on-tuple-of-type-params",
    N098Baz.f())

trait N099T[A: Any val]
  fun depth(): USize =>
    iftype A <: U8 then
      let inner: N099T[Array[A] val] = N099W[Array[A] val]
      1 + inner.depth()
    else
      0
    end
class N099W[B: Any val] is N099T[B]
  new create() => None
class N099C is N099T[U8]
primitive N099Run
  fun apply(env: Env) =>
    _P(env,
      "narrowing-inherited-iftype-recurses-at-nested-type-named-class",
      N099C.depth().string())

trait N100Foo[In: Any val]
  fun describe(x: In): String =>
    iftype In <: String then "In=String" else "In=other" end

class N100Bar[In: U8] is N100Foo[String]
  new create() => None
class N100Baz is N100Foo[U8]
  new create() => None

primitive N100Run
  fun apply(env: Env) =>
    _P(env,
      "narrowing-inherited-iftype-uses-trait-argument-not-class-param",
      N100Bar[U8].describe("s"))
    _P(env,
      "narrowing-inherited-iftype-uses-trait-argument-not-class-param",
      N100Baz.describe(3))

trait N101Tr
  fun g[A: Any val](x: A): String => "no"
  fun g[A: Any val](x: A): String iftype A <: Stringable val => x.string()

primitive N101P is N101Tr

primitive N101Run
  fun apply(env: Env) =>
    _P(env,
      "narrowing-inherited-specialization-narrows-method-type-parameter",
      N101P.g[U32](9))

trait N102T[A: Any val, B: Any val]
  fun d(a: A): String => "default"
  fun d(a: A): String iftype A <: Array[B] val => "arrB"
  fun d(a: A): String iftype A <: Array[U8] val => "arrU8"
class N102C is N102T[Array[U8] val, U8]
  new create() => None
primitive N102Run
  fun apply(env: Env) => _P(env,
    "narrowing-inherited-specialization-shadowed-by-earlier-guard",
    N102C.d([as U8: 1]))

class N103H[A: Any val]
  fun f[B: (U64 & A)](x: B): U64 => x + 1
  fun g[B: (U64 & (U64 | None))](x: B): U64 => x + 1
primitive N103Run
  fun apply(env: Env) =>
    _P(env,
      "narrowing-intersection-of-u64-and-type-param-allows-arithmetic",
      N103H[U64].f[U64](3).string() + N103H[U64].g[U64](4).string())
    _P(env,
      "narrowing-intersection-of-u64-and-type-param-allows-arithmetic",
      N103H[(U64|None)].f[U64](3).string())

interface val N104Get[A: Any val]
  fun get(): A
interface val N104Marker
primitive N104P
primitive N104P2
  fun string(): String iso^ => "p2".clone()

class val N104V[A: Any val] is N104Get[A]
  let _v: A
  new val create(v: A) => _v = v
  fun get(): A => _v

class N104G[A: Any val]
  fun f(x: (N104Get[A] & N104Marker)): String =>
    iftype A <: Stringable val then x.get().string() else "other" end

primitive N104Run
  fun apply(env: Env) =>
    _P(env,
      "narrowing-intersection-with-type-param-generic-class",
      N104G[(N104P | None)].f(N104V[(N104P | None)](N104P)))
    _P(env,
      "narrowing-intersection-with-type-param-generic-class",
      N104G[N104P2].f(N104V[N104P2](N104P2)))
    _P(env,
      "narrowing-intersection-with-type-param-generic-class",
      N104G[U8].f(N104V[U8](5)))

trait N105Foo[A: Any val]
  fun mk(): (U8 | String)
  fun f(): String =>
    let x = iftype A <: U8 then mk() else 1 end
    x.string()
class N105C is N105Foo[String]
  new create() => None
  fun mk(): String => "s"
primitive N105Run
  fun apply(env: Env) => _P(env,
    "narrowing-literal-beside-iftype-branch-that-cannot-run",
    N105C.f())

trait N106T[A: (Real[A] val & Number)]
  fun f(): A => 300

class N106C is N106T[U8]
  new create() => None

class N106D is N106T[U64]
  new create() => None

primitive N106G
  fun g[A: (Real[A] val & Number)](): A => 300

primitive N106Run
  fun apply(env: Env) =>
    _P(env,
      "narrowing-literal-out-of-range-for-type-argument-wraps",
      N106C.f().string() + " " + N106D.f().string() + " " +
      N106G.g[U8]().string())

interface val N107Get[A: Any val]
  fun get(): A
interface val N107Marker
primitive N107P
class val N107V[A: Any val] is N107Get[A]
  let _v: A
  new val create(v: A) => _v = v
  fun get(): A => _v
class N107G[A: Any val]
  let _p: (N107Get[A] & N107Marker)
  new create(p: (N107Get[A] & N107Marker)) => _p = p
  fun mk(): (N107Get[A] & N107Marker) => _p
  fun f(): String =>
    let v = mk()
    iftype A <: Stringable val then v.get().string() else "other" end
class N107H[A: Any val]
  fun f(x: (N107Get[A] & N107Marker)): String =>
    let v = x
    iftype A <: Stringable val then v.get().string() else "other" end
primitive N107Run
  fun apply(env: Env) =>
    _P(env,
      "narrowing-local-from-intersection-narrowed-by-iftype",
      N107G[(N107P | None)](N107V[(N107P | None)](N107P)).f())
    _P(env,
      "narrowing-local-from-intersection-narrowed-by-iftype",
      N107H[U8].f(N107V[U8](3)))

trait N121Foo[A: Any val]
  fun mk(): A
  fun f(): String =>
    iftype A <: Stringable val then mk().string() else "other" end
class N121Q[B2: Any val]
  let _b: B2
  new create(b: B2) => _b = b
  fun make(): N121Foo[(B2 | None)] =>
    let b = _b
    object is N121Foo[(B2 | None)] fun mk(): B2 => b end
primitive N121Run
  fun apply(env: Env) =>
    _P(env,
      "narrowing-member-only-through-iftype-allowed-captured-value",
      N121Q[U8](7).make().f())
    _P(env,
      "narrowing-member-only-through-iftype-allowed-captured-value",
      N121Q[Array[U8] val]([as U8: 1]).make().f())

trait N122Foo[A: Any val]
  fun mk(): A
  fun f(): String =>
    iftype A <: Stringable val then mk().string() else "other" end
primitive N122Mk
  fun make2[B2: Any val](): N122Foo[(B2 | None)] ref =>
    let o = object ref is N122Foo[(B2 | None)] fun mk(): (B2 | None) => None end
    o
primitive N122Run
  fun apply(env: Env) =>
    _P(env,
      "narrowing-member-only-through-iftype-allowed-literal-bound-to-local",
      N122Mk.make2[U8]().f())
    _P(env,
      "narrowing-member-only-through-iftype-allowed-literal-bound-to-local",
      N122Mk.make2[Array[U8] val]().f())

trait N123Foo[A: Any val]
  fun mk(): A
  fun f(): String =>
    iftype A <: Stringable val then mk().string() else "other" end
primitive N123Mk
  fun make[B2: Any val](): N123Foo[(B2 | None)] val =>
    object is N123Foo[(B2 | None)] fun mk(): (B2 | None) => None end
primitive N123Run
  fun apply(env: Env) =>
    _P(env,
      "narrowing-member-only-through-iftype-allowed-object-literal-val",
      N123Mk.make[U8]().f())
    _P(env,
      "narrowing-member-only-through-iftype-allowed-object-literal-val",
      N123Mk.make[Array[U8] val]().f())

trait N124Foo[A: Any val]
  fun mk(): A
  fun f(): String =>
    iftype A <: Stringable val then mk().string() else "other" end

class N124Q[B2: Any val] is N124Foo[(B2 | None)]
  let _b: B2
  new create(b: B2) => _b = b
  fun mk(): B2 => _b

primitive N124Run
  fun apply(env: Env) =>
    _P(env,
      "narrowing-member-only-through-narrowing-allowed",
      N124Q[U8](7).f())
    _P(env,
      "narrowing-member-only-through-narrowing-allowed",
      N124Q[Array[U8] val]([as U8: 1]).f())

interface N125HasFoo
  fun foo(): String
trait N125Foo[A: Any val]
  fun mk(): A
  fun f(): String => iftype A <: N125HasFoo val then mk().foo() else "other" end
class val N125G[B: Any val] is N125Foo[(B | None)]
  new val create() => None
  fun mk(): None => None
primitive N125Run
  fun apply(env: Env) => _P(env,
    "narrowing-member-only-through-narrowing-none-return-allowed",
    N125G[U8].f())

primitive N126P
trait N126Foo[A: Any val]
  fun mk(): A
  fun f(): String => iftype A <: Stringable val then mk().string() else "other" end
class val N126G[A2: Any val] is N126Foo[(A2 | None)]
  new val create() => None
  fun mk(): (A2 | None) => None
primitive N126Run
  fun apply(env: Env) => _P(env,
    "narrowing-member-only-through-narrowing-union-return-allowed",
    N126G[N126P].f())

trait N127Foo[A: Any val]
  fun mk(): A
  fun f(): String =>
    iftype A <: Stringable val then
      let v: Stringable val = mk()
      v.string()
    else "other" end
primitive N127Mk
  fun make[B2: Any val](): N127Foo[(B2 | None)] =>
    object ref is N127Foo[(B2 | None)] fun mk(): (B2 | None) => None end
primitive N127Run
  fun apply(env: Env) =>
    _P(env,
      "narrowing-member-through-iftype-accepted-after-binding-local",
      N127Mk.make[U8]().f())
    _P(env,
      "narrowing-member-through-iftype-accepted-after-binding-local",
      N127Mk.make[Array[U8] val]().f())

trait N128Foo[A: Any val]
  fun take(a: A): String => "took"
  fun f(x: A): String =>
    iftype A <: Stringable val then take(x) + x.string() else "other" end
class N128Baz is N128Foo[Array[U8] val]
  new create() => None
primitive N128Run
  fun apply(env: Env) => _P(env,
    "narrowing-method-call-in-iftype-branch-that-cannot-run",
    N128Baz.f([as U8: 1]))

trait N129Foo[A: Any val]
  fun take(y: A): String => "took"
  fun f(x: A): String =>
    iftype A <: Stringable val then take(x) else "other" end
class N129Bar is N129Foo[Array[U8] val]
  new create() => None
primitive N129Run
  fun apply(env: Env) => _P(env,
    "narrowing-narrowed-value-passed-to-inherited-method",
    N129Bar.f([as U8: 1]))

class N130G[A: Any val]
  new create() => None
  fun f(x: A): String =>
    iftype A <: Stringable val then
      iftype A <: ReadSeq[U8] val then x.string() + x.size().string() else "s" end
    else "o" end
primitive N130Run
  fun apply(env: Env) => _P(env,
    "narrowing-nested-iftype-generic-class",
    N130G[U8].f(3))

primitive N131G[A: Any val]
  fun f(x: A): String =>
    iftype A <: Stringable val then
      iftype A <: ReadSeq[U8] val then x.string() + x.size().string() else "s" end
    else "o" end
primitive N131Run
  fun apply(env: Env) => _P(env,
    "narrowing-nested-iftype-generic-primitive",
    N131G[U8].f(3))

interface val N132Scored
  fun score(): U64

interface val N132Ranked
  fun rank(): U64

primitive N132Both
  fun score(): U64 => 3
  fun rank(): U64 => 4

trait N132Group[A: Any val, C: Any val]
  fun check(a: A, c: C): U64 =>
    iftype A <: N132Scored then
      a.score()
      iftype C <: N132Ranked then a.score() + c.rank() else a.score() end
    else
      10
    end

primitive N132Combined[B: Any val] is N132Group[B, B]

primitive N132Run
  fun apply(env: Env) =>
    _P(env,
      "narrowing-nested-iftype-in-provided-method",
      N132Combined[N132Both].check(N132Both, N132Both).string())
    _P(env,
      "narrowing-nested-iftype-in-provided-method",
      N132Combined[U8].check(1, 2).string())

trait N133Foo[A: Any val]
  fun f(x: A): String =>
    iftype A <: Stringable val then
      iftype A <: ReadSeq[U8] val then x.string() + x.size().string() else "s" end
    else "o" end
class N133Bar is N133Foo[U8]
  new create() => None
primitive N133Run
  fun apply(env: Env) => _P(env,
    "narrowing-nested-iftype-inner-branch-cannot-run",
    N133Bar.f(3))

primitive N134K
  fun g[A: Any val](): String =>
    iftype A <: U8 val then let y: A = 3; y.string() else "o" end
primitive N134Run
  fun apply(env: Env) => _P(env,
    "narrowing-number-literal-typed-by-iftype-narrowed-param",
    N134K.g[String]())

primitive N135K
  fun g[A: (Any val & U8 val)](): String => let y: A = 3; y.string()
primitive N135Run
  fun apply(env: Env) => _P(env,
    "narrowing-number-literal-typed-by-intersection-bound",
    N135K.g[U8]())

trait N145Foo[A: Any val]
  fun f(a: A): U8 =>
    iftype A <: U8 val then
      return a
    end
    0

class N145Bar is N145Foo[String]
  new create() => None

primitive N145Run
  fun apply(env: Env) => _P(env,
    "narrowing-return-in-branch-that-cannot-run-trait",
    N145Bar.f("s").string())

trait N146Foo[A: Any val]
  fun f(): String =>
    iftype A <: U8 then return "early" else None end
    "late"
class N146Bar is N146Foo[String]
class N146Baz is N146Foo[U8]
primitive N146Run
  fun apply(env: Env) => _P(env,
    "narrowing-return-in-iftype-branch-per-inheritor",
    N146Bar.f()); _P(env,
    "narrowing-return-in-iftype-branch-per-inheritor",
    N146Baz.f())

interface N157Sizer
  fun apply(): USize
trait N157T[A: Any val]
  fun get(): (U64 | None) => None
  fun m(): N157Sizer ref =>
    let a = [get()]
    object ref
      fun apply(): USize => iftype A <: U8 then a.size() else 0 end
    end
class N157C is N157T[U8]
  new create() => None
  fun get(): U64 => 1
primitive N157Run
  fun apply(env: Env) => _P(env,
    "narrowing-trait-object-literal-iftype-with-captured-array",
    N157C.m()().string())

trait N158T[A: Any val]
  fun n(): String => "n"
  fun m(): String => iftype A <: Stringable val then N158G[A].n() else "other" end
class val N158G[A: Stringable val] is N158T[Array[A] val]
  new val create() => None
primitive N158Run
  fun apply(env: Env) => _P(env,
    "narrowing-type-argument-constraint-in-dead-branch-stringable-bound",
    N158G[U8].m())

trait N159T[A: Any val]
  fun n(): String => "n"
  fun m(): String => iftype A <: U8 then N159G[A].n() else "other" end
class val N159G[A: (U8 | None)] is N159T[Array[A] val]
  new val create() => None
primitive N159Run
  fun apply(env: Env) => _P(env,
    "narrowing-type-argument-constraint-in-dead-branch-union-bound",
    N159G[U8].m())

primitive N160P
trait N160Foo[A: Any val]
  fun mk(): A
  fun f(): String =>
    iftype A <: Stringable val then
      let v: Stringable val = mk()
      v.string()
    else "other" end
class N160G[A2: Any val] is N160Foo[(A2 | None)]
  new create() => None
  fun mk(): (A2 | None) => None
primitive N160Run
  fun apply(env: Env) => _P(env,
    "narrowing-union-type-argument-member-through-bound-local",
    N160G[N160P].f() + " " + N160G[U8].f())

trait N161Foo[A: Any val]
  fun mk(): A
  fun f(): String =>
    iftype A <: Stringable val then
      let s: Stringable val = mk()
      s.string()
    else "other" end

class N161Q[B2: Any val] is N161Foo[(B2 | None)]
  let _b: B2
  new create(b: B2) => _b = b
  fun mk(): B2 => _b

primitive N161Run
  fun apply(env: Env) =>
    _P(env,
      "narrowing-union-type-argument-narrowed-value-bound-to-local",
      N161Q[U8](7).f())
    _P(env,
      "narrowing-union-type-argument-narrowed-value-bound-to-local",
      N161Q[Array[U8] val]([as U8: 1]).f())

primitive N162Show
  fun apply[S: Stringable val](s: S): String => s.string()
trait N162Foo[A: Any val]
  fun mk(): A
  fun f(): String =>
    iftype A <: Stringable val then N162Show(mk()) else "other" end

class N162Q[B2: Any val] is N162Foo[(B2 | None)]
  let _b: B2
  new create(b: B2) => _b = b
  fun mk(): B2 => _b

primitive N162Run
  fun apply(env: Env) =>
    _P(env,
      "narrowing-union-type-argument-narrowed-value-infers-type-argument",
      N162Q[U8](7).f())
    _P(env,
      "narrowing-union-type-argument-narrowed-value-infers-type-argument",
      N162Q[Array[U8] val]([as U8: 1]).f())

trait N163Foo[A: Any val]
  fun f(): String =>
    iftype A <: U8 then
      None
    else
      return "other"
    end
    "u8"
class N163Bar is N163Foo[String]
primitive N163Run
  fun apply(env: Env) => _P(env,
    "narrowing-untaken-iftype-branch-leaves-later-code-reachable",
    N163Bar.f())

primitive N164Show
  fun apply[T: Any val](t: T): String =>
    iftype T <: U64 then "exact" else "wide" end
trait N164Foo[A: Any val]
  fun mk(): (U64 | None)
  fun f(): String =>
    let x = iftype A <: U8 then mk() else U64(5) end
    N164Show(x)
class N164Bar is N164Foo[String]
  new create() => None
  fun mk(): (U64 | None) => 1
primitive N164Run
  fun apply(env: Env) => _P(env,
    "narrowing-untaken-iftype-branch-local-stays-wide-with-union-result",
    N164Bar.f())

primitive N165Show
  fun apply[T: Any val](t: T): String =>
    iftype T <: U64 then "exact" else "wide" end
trait N165Foo[A: Any val]
  fun mk(): (U64 | None)
  fun f(): String =>
    let x = iftype A <: U8 then mk() else U64(5) end
    N165Show(x)
class N165Bar is N165Foo[String]
  new create() => None
  fun mk(): U64 => 1
primitive N165Run
  fun apply(env: Env) => _P(env,
    "narrowing-untaken-iftype-branch-types-local-from-trait-result",
    N165Bar.f())

primitive N166Show
  fun apply[T: Any val](t: T): String =>
    iftype T <: U64 then "exact" else "wide" end
trait N166Foo[A: Any val]
  fun mk(): (U64 | None)
  fun f(): String =>
    let x = iftype A <: U8 then mk() else U64(5) end
    N166Show(x)
class N166Bar[B: Any val] is N166Foo[B]
  new create() => None
  fun mk(): U64 => 1
primitive N166Run
  fun apply(env: Env) => _P(env,
    "narrowing-untaken-iftype-branch-types-local-generic-class",
    N166Bar[String].f())

primitive N167Show
  fun apply[T: Any val](t: T): String =>
    iftype T <: U64 then "exact" else "wide" end
trait N167Foo[A: Any val]
  fun mk(): (U64 | None)
  fun f(): String =>
    let x = iftype A <: U8 then
      let g = {(): U64 => 3} val
      mk()
    else U64(5) end
    N167Show(x)
class N167Bar is N167Foo[String]
  new create() => None
  fun mk(): U64 => 1
primitive N167Run
  fun apply(env: Env) => _P(env,
    "narrowing-untaken-iftype-branch-with-lambda-types-local-wide",
    N167Bar.f())
