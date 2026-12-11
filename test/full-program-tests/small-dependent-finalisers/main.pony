use "lib:small-dependent-finalisers-additional"

use @codegentest_small_dependent_finalisers_decrement_num_objects[None]()

class _Final
  let num: USize
  var other: (_Final | None) = None
  var other_num: USize = 0
  
  new create(n: USize) =>
    num = n

  // Each object finalises while it and its partner refer to each other. A
  // class's _final can't read `other`, so Main also gives each object its
  // partner's number in `other_num`.
  fun _final() =>
    if 1025 == (num + other_num) then
      @codegentest_small_dependent_finalisers_decrement_num_objects()
    end

actor Main
  new create(env: Env) =>
    var i: USize = 0
    let arr: Array[_Final] = Array[_Final].create(1024)
    while i < arr.space() do
      i = i + 1
      arr.push(_Final(i))
    end
    i = 0
    while i < arr.space() do
      try
        let o = arr(arr.space() - (i + 1))?
        arr(i)?.other = o
        arr(i)?.other_num = o.num
      end
      i = i + 1
    end
