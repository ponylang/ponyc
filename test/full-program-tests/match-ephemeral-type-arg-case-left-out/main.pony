// Finder[X iso^] and Finder[X iso] share one find. The case is unsafe for
// Finder[X iso], so find has no code for it, and find on a Finder[X iso^]
// doesn't take the K either.
//
// TODO(#8005): when the two have their own find, this must print "found K".
class X

trait T[A: Any #any]
  fun name(): String

trait HasEph is T[X iso^]

class K is HasEph
  fun name(): String => "K"

class Finder[B: Any #any]
  fun ref find(x: (HasEph ref | None)): (T[B] ref | None) =>
    match x
    | let t: T[B] ref => t
    end

actor Main
  new create(env: Env) =>
    match Finder[X iso^].find(K)
    | let t: T[X iso^] ref => env.out.print("found " + t.name())
    else
      env.out.print("not found")
    end

    Finder[X iso].find(None)
