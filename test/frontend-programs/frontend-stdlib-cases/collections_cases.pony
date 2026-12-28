use "collections"

class SC01FixedPair is Seq[String]
  var _first: String
  var _second: String

  new create(a: String, b: String) =>
    _first = a
    _second = b

  fun size(): USize => 2

  fun apply(i: USize): this->String ? =>
    match i
    | 0 => _first
    | 1 => _second
    else error
    end

  fun ref update(i: USize, value: String): String^ ? =>
    match i
    | 0 => _first = consume value
    | 1 => _second = consume value
    else error
    end

  fun values(): Iterator[this->String]^ =>
    let arr = Array[this->String](2)
    arr.push(_first)
    arr.push(_second)
    arr.values()

primitive SC01Run
  fun apply(out: _SyncOut) =>
    let p = SC01FixedPair("beta", "alpha")
    Sort[SC01FixedPair, String](p)
    try
      out.push("custom-type-implements-seq", p(0)?)
      out.push("custom-type-implements-seq", p(1)?)
    end

primitive SC05Run
  fun apply(collector: _Collector) =>
    let list: List[String] val = recover val
      List[String] .> push("a") .> push("b")
    end
    let list_clone: List[String] iso = list.clone()

    let set: HashSet[U32, HashEq[U32]] val = recover val
      HashSet[U32, HashEq[U32]] .> set(1) .> set(2)
    end
    let set_clone: HashSet[U32, HashEq[U32]] iso = set.clone()

    let map: HashMap[String, U32, HashEq[String]] val = recover val
      HashMap[String, U32, HashEq[String]] .> update("a", 1) .> update("b", 2)
    end
    let map_clone: HashMap[String, U32, HashEq[String]] iso = map.clone()

    SC05Receiver(collector).accept(consume list_clone, consume set_clone,
      consume map_clone)

actor SC05Receiver
  let _collector: _Collector
  new create(collector: _Collector) => _collector = collector

  be accept(
    l: List[String] iso,
    s: HashSet[U32, HashEq[U32]] iso,
    m: HashMap[String, U32, HashEq[String]] iso)
  =>
    _collector.record(0, "iftype-specialization-collection-clone-iso", "1")
