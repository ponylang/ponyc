type _Written[T: Any #any] is (T val | None)
type _WrittenAliased[T: Any #any] is (T iso! | None)
type _WrittenEphemeral[T: Any #any] is (T trn^ | None)

trait Source[X: Any #any]
  fun inherited(): X val ? => error

class Holder[T: Any #any, C: Any val, D: C] is Source[T]
  fun plain(): T ? => error
  fun aliased(): T! ? => error
  fun written(): T val ? => error
  fun ephemeral(): T iso^ ? => error
  fun aliased_iso(): T iso! ? => error
  fun from_constraint(): C ? => error
  fun same_as_constraint(): C val ? => error
  fun weaker(): D tag ? => error
  fun from_other(): D ? => error
  fun same_as_other(): D val ? => error
  fun nominal(): String val ? => error
  fun set_star[S: Any #send*](): S val ? => error
  fun set_star_plain[S: Any #any*](): S^ ? => error
  fun of_iso[I: Any iso](): I tag ? => error
  fun of_iso_aliased[I: Any iso](): I iso! ? => error
  fun of_iso_plain[I: Any iso](): I^ ? => error
  fun of_changed[M: T val](): M ? => error
  fun narrowed(x: T val) =>
    iftype T <: Any val then let same: T val = x end
    iftype T <: Any #read then let changed: T val = x end

actor Main
  new create(env: Env) =>
    None
