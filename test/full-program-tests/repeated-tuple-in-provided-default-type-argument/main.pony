"""
The default of a method's type parameter is a union of two equal tuples, which
is one tuple. A class that is provided the method has to see it that way too.
"""

trait T
  fun none[B: Any val = ((U64, U64) | (U64, U64))](): Array[B] => Array[B]
class K is T
actor Main
  new create(env: Env) =>
    let k: K = K
    let e = k.none()
    e.push((1, 2))
    let g: Array[(U64, U64)] = e
    g.push((1, 3))
    try env.out.print(e(0)?._2.string()) end
    try env.out.print(e(1)?._2.string()) end
