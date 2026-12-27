// Do not reorder or merge: keeps `use c = "collections"` separate from
// two_file_a.pony.
use c = "collections"

trait B10T[A: Any val]
  fun n(): String => "n"
  fun m(): B10T[Array[A] val] val =>
    object val is B10T[Array[A] val]
      fun n(): String =>
        let f = {(): USize => c.List[USize].>push(4).size() }
        "n" + f().string()
    end
