// Do not reorder: keep IG31ReadC declared after all uses.
class IG31C

trait IG31Kind[A: Any #read, T: Any #read]
  fun kind(): (U64 | String) => 7
  fun kind(): String iftype A <: T or A <: String box => "special"

class IG31ByArgument[A: Any #read] is IG31Kind[A, IG31ReadC]
  new create() => None

interface val IG31Chooses[A: Any #read]
  fun choose_ig31(): (U64 | String)
  fun choose_ig31(): String iftype A <: (IG31C ref | IG31C box)

primitive IG31Chooser[A: Any #read]
  fun choose_ig31(): (U64 | String) => 8
  fun choose_ig31(): String iftype A <: IG31ReadC => "special"

primitive IG31Condition[A: Any #read]
  fun apply(): String =>
    iftype A <: IG31ReadC then "yes" else "no" end

type IG31Reads is IG31Only[IG31ReadC]
type IG31Only[X: (IG31C ref | IG31C box)] is Array[X]

primitive IG31Run
  fun apply(out: _SyncOut) =>
    out.push("type-alias-declared-after-use", IG31ByArgument[IG31C val].kind().string())
    out.push("type-alias-declared-after-use", IG31ByArgument[IG31C ref].kind().string())
    out.push("type-alias-declared-after-use", IG31ByArgument[IG31C box].kind().string())

    let val_chooser: IG31Chooses[IG31C val] = IG31Chooser[IG31C val]
    let ref_chooser: IG31Chooses[IG31C ref] = IG31Chooser[IG31C ref]
    let box_chooser: IG31Chooses[IG31C box] = IG31Chooser[IG31C box]
    out.push("type-alias-declared-after-use", val_chooser.choose_ig31().string())
    out.push("type-alias-declared-after-use", ref_chooser.choose_ig31().string())
    out.push("type-alias-declared-after-use", box_chooser.choose_ig31().string())

    out.push("type-alias-declared-after-use", IG31Condition[IG31C val]() + " " + IG31Condition[IG31C ref]() + " " +
      IG31Condition[IG31C box]())

    let reads: IG31Reads = [IG31C]
    out.push("type-alias-declared-after-use", reads.size().string())

type IG31ReadC is (IG31C ref | IG31C box)
