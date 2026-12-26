// The compiler doesn't tell a G[C iso] from a G[C iso^] in a match yet
// (ponylang/ponyc#8005), so a value held through a tag member could be a
// G[C iso^] of another actor. A capture that would read and write it is an
// error, whatever other member of the operand accepts the capture, and whether
// the tag member or the pattern names G or a trait that G provides. An alias
// can hide the ^ or name the tag member.
class C
trait T[A: #any*]
class G[A: #any*] is T[A]

type Eph is C iso^
type Tagged is G[C iso] tag

primitive P
  fun same(x: (G[C iso] tag | G[C iso^] ref)) =>
    match x
    | let g: G[C iso^] ref => None
    end

  fun any(x: (G[C iso] tag | Any ref)) =>
    match x
    | let g: G[C iso^] ref => None
    end

  fun provided(x: (T[C iso] tag | Any ref)) =>
    match x
    | let g: G[C iso^] ref => None
    end

  fun provided_pattern(x: (G[C iso] tag | Any ref)) =>
    match x
    | let t: T[C iso^] ref => None
    end

  fun aliased_arg(x: (G[C iso] tag | G[Eph] ref)) =>
    match x
    | let g: G[Eph] ref => None
    end

  fun aliased_member(x: (Tagged | Any ref)) =>
    match x
    | let g: G[C iso^] ref => None
    end

actor Main
  new create(env: Env) =>
    P.same(G[C iso^])
    P.any(G[C iso^])
    P.provided(G[C iso^])
    P.provided_pattern(G[C iso^])
    P.aliased_arg(G[C iso^])
    P.aliased_member(G[C iso^])
