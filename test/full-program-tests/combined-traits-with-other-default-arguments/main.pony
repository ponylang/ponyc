// A trait can combine traits that have different default arguments for a method.
// Each type writes the method again, with its own default, and each call that
// omits the argument runs that one. The order of the traits doesn't matter.

trait val T0
  fun g(x: U8 = 10): U8

trait val T1
  fun g(x: U8 = 20): U8

trait val T01 is (T0 & T1)
trait val T10 is (T1 & T0)
trait val Deep is (T10 & T01 & T0)

trait val Max[A: Integer[A] val]
  fun h(x: U64 = A.max_value().u64()): U64

trait val Max8and16 is (Max[U8] & Max[U16])
trait val Max16and8 is (Max[U16] & Max[U8])

primitive Five is (Deep & Max8and16 & Max16and8)
  fun g(x: U8 = 5): U8 => x
  fun h(x: U64 = 55): U64 => x

primitive Six is Deep
  fun g(x: U8 = 6): U8 => x

primitive Generic
  fun apply[X: Deep](x: X): U8 => x.g()

actor Main
  new create(env: Env) =>
    let eight: Deep =
      object val is Deep
        fun g(x: U8 = 8): U8 => x
      end

    for deep in [as Deep: Five; Six; eight].values() do
      let t01: T01 = deep
      let t10: T10 = deep
      let t0: T0 = deep
      let t1: T1 = deep
      let isect: (T0 & T1) = deep
      let results =
        [ t01.g(); t10.g(); t0.g(); t1.g(); isect.g(); deep.g()
          Generic[Deep](deep); t01.g(1); t10.g(1) ]
      env.out.print(" ".join(results.values()))
    end

    let max8: Max8and16 = Five
    let max16: Max16and8 = Five
    env.out.print(max8.h().string() + " " + max16.h().string())
