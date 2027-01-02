// A call on a union of these classes puts the tuple that the class's method
// returns in a box. The box needs the heap if something keeps it. It also stays
// on the heap if the union has more types than ponyc calls directly.

trait Parser
  fun \noalloc\ parse(a: U8): (U32, (String | None))

class Named is Parser
  new create() => None
  fun \noalloc\ parse(a: U8): (U32, String) => (1 + a.u32(), "named")

class Unnamed is Parser
  new create() => None
  fun \noalloc\ parse(a: U8): (U32, None) => (2 + a.u32(), None)

class Third is Parser
  new create() => None
  fun \noalloc\ parse(a: U8): (U32, None) => (3 + a.u32(), None)

class Fourth is Parser
  new create() => None
  fun \noalloc\ parse(a: U8): (U32, None) => (4 + a.u32(), None)

class Fifth is Parser
  new create() => None
  fun \noalloc\ parse(a: U8): (U32, None) => (5 + a.u32(), None)

type Two is (Named box | Unnamed box)
type Five is (Named box | Unnamed box | Third box | Fourth box | Fifth box)

class Keeper
  var last: Any val = None

  // This doesn't allocate, so only the box can make ponyc reject the caller.
  fun \noalloc, noinline\ ref keep(x: Any val) => last = x

primitive Calls
  fun \noalloc, noinline\ kept(k: Keeper ref, p: Two) =>
    k.keep(p.parse(7))

  fun \noalloc, noinline\ five[P: Parser box](p: P): U32 => p.parse(7)._1

actor Main
  new create(env: Env) =>
    for p in [as Two: Named; Unnamed].values() do
      let keeper: Keeper ref = Keeper
      Calls.kept(keeper, p)
      match keeper.last
      | (let n: U32, _) => env.out.print(n.string())
      end
    end

    for p in [as Five: Named; Unnamed; Third; Fourth; Fifth].values() do
      env.out.print(Calls.five[Five](p).string())
    end
