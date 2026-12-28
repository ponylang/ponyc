use "collections"
use "itertools"

class SC07Outer[Info: Any #share]
  let _data: Map[String, Map[String, Info]] =
    Map[String, Map[String, Info]]

  fun test() =>
    Iter[(String, Map[String, Info] box!)](_data.pairs())
      .map[Iter[(String, Info)]]({
        (k_m) =>
          Iter[(String, Info)](k_m._2.pairs())
      })

primitive SC07Run
  fun apply(out: _SyncOut) =>
    out.push("regression-2820", "ok")
