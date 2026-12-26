// l2's X provides lib's T2 and T3, both with l2's private _Y. S declares
// bar(a: B) with no body, T2 gives bar(a: A) a body that calls y() on a, and T3
// takes bar from T2. l2 chose _Y for both traits that give bar, so C's
// inherited bar may call y() on it. Here X provides T3 before T2. The test
// expects "l2._Y".
use l2 = "l2"
class C is l2.X
  new create() => None
actor Main
  new create(env: Env) => env.out.print(l2.Run(C))
