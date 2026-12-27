use @pony_exitcode[None](code: I32)
use @pony_get_exitcode[I32]()
use @pony_triggergc[None](ctx: Pointer[None])
use @pony_ctx[Pointer[None]]()

// The C beside a bare lambda is a tag where Main holds it, so the collector
// must not follow its field, and the Mark in it is freed.
//
// A Stored is stored in place with the descriptor of (Widest, C ref). That tuple
// is the widest one only if the `^` in its result doesn't count. The number of a
// GI[MakesIso] then is the one that returns a String, so Widest and MovedTo
// aren't related. A Narrower moves to a MovedTo.

class Mark
  new create() => None
  fun _final() => @pony_exitcode(@pony_get_exitcode() + 1)

class C
  let _mark: Mark = Mark
  new create() => None

class X

interface val MakesIso
  fun f(): X iso

interface val MakesEphemeral
  fun f(): X iso^

interface val GI[A: Any val]
  fun number(): String iftype A <: MakesEphemeral
  fun number(): U8 iftype A <: Any val
  fun number(): (U8 | String)

interface val HasU8
  fun number(): U8

type Widest is @{(GI[MakesIso]): X iso^}
type Narrower is @{(GI[MakesIso]): X iso}
type MovedTo is @{(HasU8): X iso}

type Stored is ((Widest, C ref) | (Narrower, C tag))
type Boxed is ((Widest, C ref) | (MovedTo, C tag))

actor Main
  let _env: Env
  let _boxed: Array[(Boxed | None)] = _boxed.create()
  let _stored: Array[(Stored | None)] = _stored.create()

  new create(env: Env) =>
    _env = env
    let moved_to: MovedTo = @{(x: HasU8): X iso => recover X end}
    let narrower: Narrower = moved_to

    let moved: Stored = (narrower, C)
    let boxed: Boxed = moved
    _boxed.push(boxed)

    let stored: Stored = (narrower, C)
    _stored.push(stored)
    collect(3)

  be collect(n: USize) =>
    @pony_triggergc(@pony_ctx())
    if n > 0 then collect(n - 1) else check() end

  fun ref check() =>
    let freed = @pony_get_exitcode()
    @pony_exitcode(0)
    _env.out.print(if freed == 2 then "freed" else freed.string() end)
    _env.out.print((_boxed.size() + _stored.size()).string())
