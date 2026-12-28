trait T067T0
  fun name(): String => "t0"
  fun val fa(): T067T1 val =>
    let me = this
    object val is T067T1
      fun name(): String => "a" + me.name()
    end
  fun val fb(): T067T1 val =>
    let me = this
    object val is T067T1
      fun name(): String => "b" + me.name()
    end
trait T067T1
  fun name(): String => "t1"
  fun val fa(): T067T2 val =>
    let me = this
    object val is T067T2
      fun name(): String => "a" + me.name()
    end
  fun val fb(): T067T2 val =>
    let me = this
    object val is T067T2
      fun name(): String => "b" + me.name()
    end
trait T067T2
  fun name(): String => "t2"
  fun val fa(): T067T3 val =>
    let me = this
    object val is T067T3
      fun name(): String => "a" + me.name()
    end
  fun val fb(): T067T3 val =>
    let me = this
    object val is T067T3
      fun name(): String => "b" + me.name()
    end
trait T067T3
  fun name(): String => "t3"
  fun val fa(): T067T4 val =>
    let me = this
    object val is T067T4
      fun name(): String => "a" + me.name()
    end
  fun val fb(): T067T4 val =>
    let me = this
    object val is T067T4
      fun name(): String => "b" + me.name()
    end
trait T067T4
  fun name(): String => "t4"
  fun val fa(): T067T5 val =>
    let me = this
    object val is T067T5
      fun name(): String => "a" + me.name()
    end
  fun val fb(): T067T5 val =>
    let me = this
    object val is T067T5
      fun name(): String => "b" + me.name()
    end
trait T067T5
  fun name(): String => "t5"
  fun val fa(): T067T6 val =>
    let me = this
    object val is T067T6
      fun name(): String => "a" + me.name()
    end
  fun val fb(): T067T6 val =>
    let me = this
    object val is T067T6
      fun name(): String => "b" + me.name()
    end
trait T067T6
  fun name(): String => "t6"
  fun val fa(): T067T7 val =>
    let me = this
    object val is T067T7
      fun name(): String => "a" + me.name()
    end
  fun val fb(): T067T7 val =>
    let me = this
    object val is T067T7
      fun name(): String => "b" + me.name()
    end
trait T067T7
  fun name(): String => "t7"
  fun val fa(): T067T8 val =>
    let me = this
    object val is T067T8
      fun name(): String => "a" + me.name()
    end
  fun val fb(): T067T8 val =>
    let me = this
    object val is T067T8
      fun name(): String => "b" + me.name()
    end
trait T067T8
  fun name(): String => "t8"
  fun val fa(): T067T9 val =>
    let me = this
    object val is T067T9
      fun name(): String => "a" + me.name()
    end
  fun val fb(): T067T9 val =>
    let me = this
    object val is T067T9
      fun name(): String => "b" + me.name()
    end
trait T067T9
  fun name(): String => "t9"
  fun val fa(): T067T10 val =>
    let me = this
    object val is T067T10
      fun name(): String => "a" + me.name()
    end
  fun val fb(): T067T10 val =>
    let me = this
    object val is T067T10
      fun name(): String => "b" + me.name()
    end
trait T067T10
  fun name(): String => "t10"
  fun val fa(): T067T11 val =>
    let me = this
    object val is T067T11
      fun name(): String => "a" + me.name()
    end
  fun val fb(): T067T11 val =>
    let me = this
    object val is T067T11
      fun name(): String => "b" + me.name()
    end
trait T067T11
  fun name(): String => "t11"
  fun val fa(): T067T12 val =>
    let me = this
    object val is T067T12
      fun name(): String => "a" + me.name()
    end
  fun val fb(): T067T12 val =>
    let me = this
    object val is T067T12
      fun name(): String => "b" + me.name()
    end
trait T067T12
  fun name(): String => "t12"
class val T067C is T067T0
  new val create() => None
primitive T067Run
  fun apply(env: Env) =>
    _P(env,
      "trait-literal-growth-12-trait-chain-two-literals-each",
      T067C.fa().fb().name())

trait T068T0
  fun name(): String => "t0"
  fun val fa(): T068T1 val =>
    let me = this
    object val is T068T1
      fun name(): String => "a" + me.name()
    end
  fun val fb(): T068T1 val =>
    let me = this
    object val is T068T1
      fun name(): String => "b" + me.name()
    end
trait T068T1
  fun name(): String => "t1"
  fun val fa(): T068T2 val =>
    let me = this
    object val is T068T2
      fun name(): String => "a" + me.name()
    end
  fun val fb(): T068T2 val =>
    let me = this
    object val is T068T2
      fun name(): String => "b" + me.name()
    end
trait T068T2
  fun name(): String => "t2"
  fun val fa(): T068T3 val =>
    let me = this
    object val is T068T3
      fun name(): String => "a" + me.name()
    end
  fun val fb(): T068T3 val =>
    let me = this
    object val is T068T3
      fun name(): String => "b" + me.name()
    end
trait T068T3
  fun name(): String => "t3"
  fun val fa(): T068T4 val =>
    let me = this
    object val is T068T4
      fun name(): String => "a" + me.name()
    end
  fun val fb(): T068T4 val =>
    let me = this
    object val is T068T4
      fun name(): String => "b" + me.name()
    end
trait T068T4
  fun name(): String => "t4"
  fun val fa(): T068T5 val =>
    let me = this
    object val is T068T5
      fun name(): String => "a" + me.name()
    end
  fun val fb(): T068T5 val =>
    let me = this
    object val is T068T5
      fun name(): String => "b" + me.name()
    end
trait T068T5
  fun name(): String => "t5"
  fun val fa(): T068T6 val =>
    let me = this
    object val is T068T6
      fun name(): String => "a" + me.name()
    end
  fun val fb(): T068T6 val =>
    let me = this
    object val is T068T6
      fun name(): String => "b" + me.name()
    end
trait T068T6
  fun name(): String => "t6"
  fun val fa(): T068T7 val =>
    let me = this
    object val is T068T7
      fun name(): String => "a" + me.name()
    end
  fun val fb(): T068T7 val =>
    let me = this
    object val is T068T7
      fun name(): String => "b" + me.name()
    end
trait T068T7
  fun name(): String => "t7"
  fun val fa(): T068T8 val =>
    let me = this
    object val is T068T8
      fun name(): String => "a" + me.name()
    end
  fun val fb(): T068T8 val =>
    let me = this
    object val is T068T8
      fun name(): String => "b" + me.name()
    end
trait T068T8
  fun name(): String => "t8"
  fun val fa(): T068T9 val =>
    let me = this
    object val is T068T9
      fun name(): String => "a" + me.name()
    end
  fun val fb(): T068T9 val =>
    let me = this
    object val is T068T9
      fun name(): String => "b" + me.name()
    end
trait T068T9
  fun name(): String => "t9"
  fun val fa(): T068T10 val =>
    let me = this
    object val is T068T10
      fun name(): String => "a" + me.name()
    end
  fun val fb(): T068T10 val =>
    let me = this
    object val is T068T10
      fun name(): String => "b" + me.name()
    end
trait T068T10
  fun name(): String => "t10"
  fun val fa(): T068T11 val =>
    let me = this
    object val is T068T11
      fun name(): String => "a" + me.name()
    end
  fun val fb(): T068T11 val =>
    let me = this
    object val is T068T11
      fun name(): String => "b" + me.name()
    end
trait T068T11
  fun name(): String => "t11"
  fun val fa(): T068T12 val =>
    let me = this
    object val is T068T12
      fun name(): String => "a" + me.name()
    end
  fun val fb(): T068T12 val =>
    let me = this
    object val is T068T12
      fun name(): String => "b" + me.name()
    end
trait T068T12
  fun name(): String => "t12"
  fun val fa(): T068T13 val =>
    let me = this
    object val is T068T13
      fun name(): String => "a" + me.name()
    end
  fun val fb(): T068T13 val =>
    let me = this
    object val is T068T13
      fun name(): String => "b" + me.name()
    end
trait T068T13
  fun name(): String => "t13"
  fun val fa(): T068T14 val =>
    let me = this
    object val is T068T14
      fun name(): String => "a" + me.name()
    end
  fun val fb(): T068T14 val =>
    let me = this
    object val is T068T14
      fun name(): String => "b" + me.name()
    end
trait T068T14
  fun name(): String => "t14"
  fun val fa(): T068T15 val =>
    let me = this
    object val is T068T15
      fun name(): String => "a" + me.name()
    end
  fun val fb(): T068T15 val =>
    let me = this
    object val is T068T15
      fun name(): String => "b" + me.name()
    end
trait T068T15
  fun name(): String => "t15"
  fun val fa(): T068T16 val =>
    let me = this
    object val is T068T16
      fun name(): String => "a" + me.name()
    end
  fun val fb(): T068T16 val =>
    let me = this
    object val is T068T16
      fun name(): String => "b" + me.name()
    end
trait T068T16
  fun name(): String => "t16"
class val T068C is T068T0
  new val create() => None
primitive T068Run
  fun apply(env: Env) =>
    _P(env,
      "trait-literal-growth-16-trait-chain-two-literals-each",
      T068C.fa().fb().name())

trait T069T0
  fun name(): String => "t0"
  fun val fa(): T069T1 val =>
    let me = this
    object val is T069T1
      fun name(): String => "a" + me.name()
    end
  fun val fb(): T069T1 val =>
    let me = this
    object val is T069T1
      fun name(): String => "b" + me.name()
    end
trait T069T1
  fun name(): String => "t1"
  fun val fa(): T069T2 val =>
    let me = this
    object val is T069T2
      fun name(): String => "a" + me.name()
    end
  fun val fb(): T069T2 val =>
    let me = this
    object val is T069T2
      fun name(): String => "b" + me.name()
    end
trait T069T2
  fun name(): String => "t2"
  fun val fa(): T069T3 val =>
    let me = this
    object val is T069T3
      fun name(): String => "a" + me.name()
    end
  fun val fb(): T069T3 val =>
    let me = this
    object val is T069T3
      fun name(): String => "b" + me.name()
    end
trait T069T3
  fun name(): String => "t3"
  fun val fa(): T069T4 val =>
    let me = this
    object val is T069T4
      fun name(): String => "a" + me.name()
    end
  fun val fb(): T069T4 val =>
    let me = this
    object val is T069T4
      fun name(): String => "b" + me.name()
    end
trait T069T4
  fun name(): String => "t4"
class val T069C is T069T0
  new val create() => None
primitive T069Run
  fun apply(env: Env) =>
    _P(env,
      "trait-literal-growth-4-trait-chain-two-literals-each",
      T069C.fa().fb().name())

trait T070T0
  fun name(): String => "t0"
  fun val fa(): T070T1 val =>
    let me = this
    object val is T070T1
      fun name(): String => "a" + me.name()
    end
  fun val fb(): T070T1 val =>
    let me = this
    object val is T070T1
      fun name(): String => "b" + me.name()
    end
trait T070T1
  fun name(): String => "t1"
  fun val fa(): T070T2 val =>
    let me = this
    object val is T070T2
      fun name(): String => "a" + me.name()
    end
  fun val fb(): T070T2 val =>
    let me = this
    object val is T070T2
      fun name(): String => "b" + me.name()
    end
trait T070T2
  fun name(): String => "t2"
  fun val fa(): T070T3 val =>
    let me = this
    object val is T070T3
      fun name(): String => "a" + me.name()
    end
  fun val fb(): T070T3 val =>
    let me = this
    object val is T070T3
      fun name(): String => "b" + me.name()
    end
trait T070T3
  fun name(): String => "t3"
  fun val fa(): T070T4 val =>
    let me = this
    object val is T070T4
      fun name(): String => "a" + me.name()
    end
  fun val fb(): T070T4 val =>
    let me = this
    object val is T070T4
      fun name(): String => "b" + me.name()
    end
trait T070T4
  fun name(): String => "t4"
  fun val fa(): T070T5 val =>
    let me = this
    object val is T070T5
      fun name(): String => "a" + me.name()
    end
  fun val fb(): T070T5 val =>
    let me = this
    object val is T070T5
      fun name(): String => "b" + me.name()
    end
trait T070T5
  fun name(): String => "t5"
  fun val fa(): T070T6 val =>
    let me = this
    object val is T070T6
      fun name(): String => "a" + me.name()
    end
  fun val fb(): T070T6 val =>
    let me = this
    object val is T070T6
      fun name(): String => "b" + me.name()
    end
trait T070T6
  fun name(): String => "t6"
  fun val fa(): T070T7 val =>
    let me = this
    object val is T070T7
      fun name(): String => "a" + me.name()
    end
  fun val fb(): T070T7 val =>
    let me = this
    object val is T070T7
      fun name(): String => "b" + me.name()
    end
trait T070T7
  fun name(): String => "t7"
  fun val fa(): T070T8 val =>
    let me = this
    object val is T070T8
      fun name(): String => "a" + me.name()
    end
  fun val fb(): T070T8 val =>
    let me = this
    object val is T070T8
      fun name(): String => "b" + me.name()
    end
trait T070T8
  fun name(): String => "t8"
class val T070C is T070T0
  new val create() => None
primitive T070Run
  fun apply(env: Env) =>
    _P(env,
      "trait-literal-growth-8-trait-chain-two-literals-each",
      T070C.fa().fb().name())

primitive T071P0
primitive T071P1
primitive T071P2
primitive T071P3
primitive T071P4
primitive T071P5
primitive T071P6
primitive T071P7
primitive T071P8
primitive T071P9
primitive T071P10
primitive T071P11
primitive T071P12
primitive T071P13
primitive T071P14
primitive T071P15
primitive T071P16
primitive T071P17
trait T071T[A0: Any val, A1: Any val, A2: Any val, A3: Any val, A4: Any val, A5: Any val, A6: Any val, A7: Any val, A8: Any val, A9: Any val, A10: Any val, A11: Any val, A12: Any val, A13: Any val, A14: Any val, A15: Any val, A16: Any val, A17: Any val]
  fun name(): String => "t"
  fun rot(): T071T[A1, A2, A3, A4, A0, A6, A7, A8, A9, A10, A11, A12, A13, A14, A15, A16, A17, A5] val
class val T071R[A0: Any val, A1: Any val, A2: Any val, A3: Any val, A4: Any val, A5: Any val, A6: Any val, A7: Any val, A8: Any val, A9: Any val, A10: Any val, A11: Any val, A12: Any val, A13: Any val, A14: Any val, A15: Any val, A16: Any val, A17: Any val] is T071T[A0, A1, A2, A3, A4, A5, A6, A7, A8, A9, A10, A11, A12, A13, A14, A15, A16, A17]
  new val create() => None
  fun rot(): T071T[A1, A2, A3, A4, A0, A6, A7, A8, A9, A10, A11, A12, A13, A14, A15, A16, A17, A5] val => T071R[A1, A2, A3, A4, A0, A6, A7, A8, A9, A10, A11, A12, A13, A14, A15, A16, A17, A5]
class T071C is T071T[T071P0, T071P1, T071P2, T071P3, T071P4, T071P5, T071P6, T071P7, T071P8, T071P9, T071P10, T071P11, T071P12, T071P13, T071P14, T071P15, T071P16, T071P17]
  new create() => None
  fun rot(): T071T[T071P1, T071P2, T071P3, T071P4, T071P0, T071P6, T071P7, T071P8, T071P9, T071P10, T071P11, T071P12, T071P13, T071P14, T071P15, T071P16, T071P17, T071P5] val => T071R[T071P1, T071P2, T071P3, T071P4, T071P0, T071P6, T071P7, T071P8, T071P9, T071P10, T071P11, T071P12, T071P13, T071P14, T071P15, T071P16, T071P17, T071P5]
primitive T071Run
  fun apply(env: Env) => _P(env,
    "trait-literal-growth-control-18-parameter-rotation-named-class",
    T071C.rot().rot().name())

trait T083T[A: Stringable val]
  fun mk(a: A): {(): String} val => {()(a): String => a.string()} val
primitive T083P1 is Stringable
  fun string(): String iso^ => "p".clone()
class T083C1 is T083T[T083P1]
  new create() => None
primitive T083P2 is Stringable
  fun string(): String iso^ => "p".clone()
class T083C2 is T083T[T083P2]
  new create() => None
primitive T083P3 is Stringable
  fun string(): String iso^ => "p".clone()
class T083C3 is T083T[T083P3]
  new create() => None
primitive T083P4 is Stringable
  fun string(): String iso^ => "p".clone()
class T083C4 is T083T[T083P4]
  new create() => None
primitive T083P5 is Stringable
  fun string(): String iso^ => "p".clone()
class T083C5 is T083T[T083P5]
  new create() => None
primitive T083P6 is Stringable
  fun string(): String iso^ => "p".clone()
class T083C6 is T083T[T083P6]
  new create() => None
primitive T083P7 is Stringable
  fun string(): String iso^ => "p".clone()
class T083C7 is T083T[T083P7]
  new create() => None
primitive T083P8 is Stringable
  fun string(): String iso^ => "p".clone()
class T083C8 is T083T[T083P8]
  new create() => None
primitive T083P9 is Stringable
  fun string(): String iso^ => "p".clone()
class T083C9 is T083T[T083P9]
  new create() => None
primitive T083P10 is Stringable
  fun string(): String iso^ => "p".clone()
class T083C10 is T083T[T083P10]
  new create() => None
primitive T083P11 is Stringable
  fun string(): String iso^ => "p".clone()
class T083C11 is T083T[T083P11]
  new create() => None
primitive T083P12 is Stringable
  fun string(): String iso^ => "p".clone()
class T083C12 is T083T[T083P12]
  new create() => None
primitive T083P13 is Stringable
  fun string(): String iso^ => "p".clone()
class T083C13 is T083T[T083P13]
  new create() => None
primitive T083P14 is Stringable
  fun string(): String iso^ => "p".clone()
class T083C14 is T083T[T083P14]
  new create() => None
primitive T083P15 is Stringable
  fun string(): String iso^ => "p".clone()
class T083C15 is T083T[T083P15]
  new create() => None
primitive T083P16 is Stringable
  fun string(): String iso^ => "p".clone()
class T083C16 is T083T[T083P16]
  new create() => None
primitive T083P17 is Stringable
  fun string(): String iso^ => "p".clone()
class T083C17 is T083T[T083P17]
  new create() => None
primitive T083P18 is Stringable
  fun string(): String iso^ => "p".clone()
class T083C18 is T083T[T083P18]
  new create() => None
primitive T083P19 is Stringable
  fun string(): String iso^ => "p".clone()
class T083C19 is T083T[T083P19]
  new create() => None
primitive T083P20 is Stringable
  fun string(): String iso^ => "p".clone()
class T083C20 is T083T[T083P20]
  new create() => None
primitive T083P21 is Stringable
  fun string(): String iso^ => "p".clone()
class T083C21 is T083T[T083P21]
  new create() => None
primitive T083P22 is Stringable
  fun string(): String iso^ => "p".clone()
class T083C22 is T083T[T083P22]
  new create() => None
primitive T083P23 is Stringable
  fun string(): String iso^ => "p".clone()
class T083C23 is T083T[T083P23]
  new create() => None
primitive T083P24 is Stringable
  fun string(): String iso^ => "p".clone()
class T083C24 is T083T[T083P24]
  new create() => None
primitive T083P25 is Stringable
  fun string(): String iso^ => "p".clone()
class T083C25 is T083T[T083P25]
  new create() => None
primitive T083P26 is Stringable
  fun string(): String iso^ => "p".clone()
class T083C26 is T083T[T083P26]
  new create() => None
primitive T083P27 is Stringable
  fun string(): String iso^ => "p".clone()
class T083C27 is T083T[T083P27]
  new create() => None
primitive T083P28 is Stringable
  fun string(): String iso^ => "p".clone()
class T083C28 is T083T[T083P28]
  new create() => None
primitive T083P29 is Stringable
  fun string(): String iso^ => "p".clone()
class T083C29 is T083T[T083P29]
  new create() => None
primitive T083P30 is Stringable
  fun string(): String iso^ => "p".clone()
class T083C30 is T083T[T083P30]
  new create() => None
primitive T083P31 is Stringable
  fun string(): String iso^ => "p".clone()
class T083C31 is T083T[T083P31]
  new create() => None
primitive T083P32 is Stringable
  fun string(): String iso^ => "p".clone()
class T083C32 is T083T[T083P32]
  new create() => None
primitive T083P33 is Stringable
  fun string(): String iso^ => "p".clone()
class T083C33 is T083T[T083P33]
  new create() => None
primitive T083P34 is Stringable
  fun string(): String iso^ => "p".clone()
class T083C34 is T083T[T083P34]
  new create() => None
primitive T083P35 is Stringable
  fun string(): String iso^ => "p".clone()
class T083C35 is T083T[T083P35]
  new create() => None
primitive T083P36 is Stringable
  fun string(): String iso^ => "p".clone()
class T083C36 is T083T[T083P36]
  new create() => None
primitive T083P37 is Stringable
  fun string(): String iso^ => "p".clone()
class T083C37 is T083T[T083P37]
  new create() => None
primitive T083P38 is Stringable
  fun string(): String iso^ => "p".clone()
class T083C38 is T083T[T083P38]
  new create() => None
primitive T083P39 is Stringable
  fun string(): String iso^ => "p".clone()
class T083C39 is T083T[T083P39]
  new create() => None
primitive T083P40 is Stringable
  fun string(): String iso^ => "p".clone()
class T083C40 is T083T[T083P40]
  new create() => None
primitive T083P41 is Stringable
  fun string(): String iso^ => "p".clone()
class T083C41 is T083T[T083P41]
  new create() => None
primitive T083P42 is Stringable
  fun string(): String iso^ => "p".clone()
class T083C42 is T083T[T083P42]
  new create() => None
primitive T083P43 is Stringable
  fun string(): String iso^ => "p".clone()
class T083C43 is T083T[T083P43]
  new create() => None
primitive T083P44 is Stringable
  fun string(): String iso^ => "p".clone()
class T083C44 is T083T[T083P44]
  new create() => None
primitive T083P45 is Stringable
  fun string(): String iso^ => "p".clone()
class T083C45 is T083T[T083P45]
  new create() => None
primitive T083P46 is Stringable
  fun string(): String iso^ => "p".clone()
class T083C46 is T083T[T083P46]
  new create() => None
primitive T083P47 is Stringable
  fun string(): String iso^ => "p".clone()
class T083C47 is T083T[T083P47]
  new create() => None
primitive T083P48 is Stringable
  fun string(): String iso^ => "p".clone()
class T083C48 is T083T[T083P48]
  new create() => None
primitive T083P49 is Stringable
  fun string(): String iso^ => "p".clone()
class T083C49 is T083T[T083P49]
  new create() => None
primitive T083P50 is Stringable
  fun string(): String iso^ => "p".clone()
class T083C50 is T083T[T083P50]
  new create() => None
primitive T083P51 is Stringable
  fun string(): String iso^ => "p".clone()
class T083C51 is T083T[T083P51]
  new create() => None
primitive T083P52 is Stringable
  fun string(): String iso^ => "p".clone()
class T083C52 is T083T[T083P52]
  new create() => None
primitive T083P53 is Stringable
  fun string(): String iso^ => "p".clone()
class T083C53 is T083T[T083P53]
  new create() => None
primitive T083P54 is Stringable
  fun string(): String iso^ => "p".clone()
class T083C54 is T083T[T083P54]
  new create() => None
primitive T083P55 is Stringable
  fun string(): String iso^ => "p".clone()
class T083C55 is T083T[T083P55]
  new create() => None
primitive T083P56 is Stringable
  fun string(): String iso^ => "p".clone()
class T083C56 is T083T[T083P56]
  new create() => None
primitive T083P57 is Stringable
  fun string(): String iso^ => "p".clone()
class T083C57 is T083T[T083P57]
  new create() => None
primitive T083P58 is Stringable
  fun string(): String iso^ => "p".clone()
class T083C58 is T083T[T083P58]
  new create() => None
primitive T083P59 is Stringable
  fun string(): String iso^ => "p".clone()
class T083C59 is T083T[T083P59]
  new create() => None
primitive T083P60 is Stringable
  fun string(): String iso^ => "p".clone()
class T083C60 is T083T[T083P60]
  new create() => None
primitive T083P61 is Stringable
  fun string(): String iso^ => "p".clone()
class T083C61 is T083T[T083P61]
  new create() => None
primitive T083P62 is Stringable
  fun string(): String iso^ => "p".clone()
class T083C62 is T083T[T083P62]
  new create() => None
primitive T083P63 is Stringable
  fun string(): String iso^ => "p".clone()
class T083C63 is T083T[T083P63]
  new create() => None
primitive T083P64 is Stringable
  fun string(): String iso^ => "p".clone()
class T083C64 is T083T[T083P64]
  new create() => None
primitive T083P65 is Stringable
  fun string(): String iso^ => "p".clone()
class T083C65 is T083T[T083P65]
  new create() => None
primitive T083P66 is Stringable
  fun string(): String iso^ => "p".clone()
class T083C66 is T083T[T083P66]
  new create() => None
primitive T083P67 is Stringable
  fun string(): String iso^ => "p".clone()
class T083C67 is T083T[T083P67]
  new create() => None
primitive T083P68 is Stringable
  fun string(): String iso^ => "p".clone()
class T083C68 is T083T[T083P68]
  new create() => None
primitive T083P69 is Stringable
  fun string(): String iso^ => "p".clone()
class T083C69 is T083T[T083P69]
  new create() => None
primitive T083P70 is Stringable
  fun string(): String iso^ => "p".clone()
class T083C70 is T083T[T083P70]
  new create() => None
primitive T083P71 is Stringable
  fun string(): String iso^ => "p".clone()
class T083C71 is T083T[T083P71]
  new create() => None
primitive T083P72 is Stringable
  fun string(): String iso^ => "p".clone()
class T083C72 is T083T[T083P72]
  new create() => None
primitive T083P73 is Stringable
  fun string(): String iso^ => "p".clone()
class T083C73 is T083T[T083P73]
  new create() => None
primitive T083P74 is Stringable
  fun string(): String iso^ => "p".clone()
class T083C74 is T083T[T083P74]
  new create() => None
primitive T083P75 is Stringable
  fun string(): String iso^ => "p".clone()
class T083C75 is T083T[T083P75]
  new create() => None
primitive T083P76 is Stringable
  fun string(): String iso^ => "p".clone()
class T083C76 is T083T[T083P76]
  new create() => None
primitive T083P77 is Stringable
  fun string(): String iso^ => "p".clone()
class T083C77 is T083T[T083P77]
  new create() => None
primitive T083P78 is Stringable
  fun string(): String iso^ => "p".clone()
class T083C78 is T083T[T083P78]
  new create() => None
primitive T083P79 is Stringable
  fun string(): String iso^ => "p".clone()
class T083C79 is T083T[T083P79]
  new create() => None
primitive T083P80 is Stringable
  fun string(): String iso^ => "p".clone()
class T083C80 is T083T[T083P80]
  new create() => None
primitive T083P81 is Stringable
  fun string(): String iso^ => "p".clone()
class T083C81 is T083T[T083P81]
  new create() => None
primitive T083P82 is Stringable
  fun string(): String iso^ => "p".clone()
class T083C82 is T083T[T083P82]
  new create() => None
primitive T083P83 is Stringable
  fun string(): String iso^ => "p".clone()
class T083C83 is T083T[T083P83]
  new create() => None
primitive T083P84 is Stringable
  fun string(): String iso^ => "p".clone()
class T083C84 is T083T[T083P84]
  new create() => None
primitive T083P85 is Stringable
  fun string(): String iso^ => "p".clone()
class T083C85 is T083T[T083P85]
  new create() => None
primitive T083P86 is Stringable
  fun string(): String iso^ => "p".clone()
class T083C86 is T083T[T083P86]
  new create() => None
primitive T083P87 is Stringable
  fun string(): String iso^ => "p".clone()
class T083C87 is T083T[T083P87]
  new create() => None
primitive T083P88 is Stringable
  fun string(): String iso^ => "p".clone()
class T083C88 is T083T[T083P88]
  new create() => None
primitive T083P89 is Stringable
  fun string(): String iso^ => "p".clone()
class T083C89 is T083T[T083P89]
  new create() => None
primitive T083P90 is Stringable
  fun string(): String iso^ => "p".clone()
class T083C90 is T083T[T083P90]
  new create() => None
primitive T083P91 is Stringable
  fun string(): String iso^ => "p".clone()
class T083C91 is T083T[T083P91]
  new create() => None
primitive T083P92 is Stringable
  fun string(): String iso^ => "p".clone()
class T083C92 is T083T[T083P92]
  new create() => None
primitive T083P93 is Stringable
  fun string(): String iso^ => "p".clone()
class T083C93 is T083T[T083P93]
  new create() => None
primitive T083P94 is Stringable
  fun string(): String iso^ => "p".clone()
class T083C94 is T083T[T083P94]
  new create() => None
primitive T083P95 is Stringable
  fun string(): String iso^ => "p".clone()
class T083C95 is T083T[T083P95]
  new create() => None
primitive T083P96 is Stringable
  fun string(): String iso^ => "p".clone()
class T083C96 is T083T[T083P96]
  new create() => None
primitive T083P97 is Stringable
  fun string(): String iso^ => "p".clone()
class T083C97 is T083T[T083P97]
  new create() => None
primitive T083P98 is Stringable
  fun string(): String iso^ => "p".clone()
class T083C98 is T083T[T083P98]
  new create() => None
primitive T083P99 is Stringable
  fun string(): String iso^ => "p".clone()
class T083C99 is T083T[T083P99]
  new create() => None
primitive T083P100 is Stringable
  fun string(): String iso^ => "p".clone()
class T083C100 is T083T[T083P100]
  new create() => None
primitive T083P101 is Stringable
  fun string(): String iso^ => "p".clone()
class T083C101 is T083T[T083P101]
  new create() => None
primitive T083P102 is Stringable
  fun string(): String iso^ => "p".clone()
class T083C102 is T083T[T083P102]
  new create() => None
primitive T083P103 is Stringable
  fun string(): String iso^ => "p".clone()
class T083C103 is T083T[T083P103]
  new create() => None
primitive T083P104 is Stringable
  fun string(): String iso^ => "p".clone()
class T083C104 is T083T[T083P104]
  new create() => None
primitive T083P105 is Stringable
  fun string(): String iso^ => "p".clone()
class T083C105 is T083T[T083P105]
  new create() => None
primitive T083P106 is Stringable
  fun string(): String iso^ => "p".clone()
class T083C106 is T083T[T083P106]
  new create() => None
primitive T083P107 is Stringable
  fun string(): String iso^ => "p".clone()
class T083C107 is T083T[T083P107]
  new create() => None
primitive T083P108 is Stringable
  fun string(): String iso^ => "p".clone()
class T083C108 is T083T[T083P108]
  new create() => None
primitive T083P109 is Stringable
  fun string(): String iso^ => "p".clone()
class T083C109 is T083T[T083P109]
  new create() => None
primitive T083P110 is Stringable
  fun string(): String iso^ => "p".clone()
class T083C110 is T083T[T083P110]
  new create() => None
primitive T083P111 is Stringable
  fun string(): String iso^ => "p".clone()
class T083C111 is T083T[T083P111]
  new create() => None
primitive T083P112 is Stringable
  fun string(): String iso^ => "p".clone()
class T083C112 is T083T[T083P112]
  new create() => None
primitive T083P113 is Stringable
  fun string(): String iso^ => "p".clone()
class T083C113 is T083T[T083P113]
  new create() => None
primitive T083P114 is Stringable
  fun string(): String iso^ => "p".clone()
class T083C114 is T083T[T083P114]
  new create() => None
primitive T083P115 is Stringable
  fun string(): String iso^ => "p".clone()
class T083C115 is T083T[T083P115]
  new create() => None
primitive T083P116 is Stringable
  fun string(): String iso^ => "p".clone()
class T083C116 is T083T[T083P116]
  new create() => None
primitive T083P117 is Stringable
  fun string(): String iso^ => "p".clone()
class T083C117 is T083T[T083P117]
  new create() => None
primitive T083P118 is Stringable
  fun string(): String iso^ => "p".clone()
class T083C118 is T083T[T083P118]
  new create() => None
primitive T083P119 is Stringable
  fun string(): String iso^ => "p".clone()
class T083C119 is T083T[T083P119]
  new create() => None
primitive T083P120 is Stringable
  fun string(): String iso^ => "p".clone()
class T083C120 is T083T[T083P120]
  new create() => None
primitive T083P121 is Stringable
  fun string(): String iso^ => "p".clone()
class T083C121 is T083T[T083P121]
  new create() => None
primitive T083P122 is Stringable
  fun string(): String iso^ => "p".clone()
class T083C122 is T083T[T083P122]
  new create() => None
primitive T083P123 is Stringable
  fun string(): String iso^ => "p".clone()
class T083C123 is T083T[T083P123]
  new create() => None
primitive T083P124 is Stringable
  fun string(): String iso^ => "p".clone()
class T083C124 is T083T[T083P124]
  new create() => None
primitive T083P125 is Stringable
  fun string(): String iso^ => "p".clone()
class T083C125 is T083T[T083P125]
  new create() => None
primitive T083P126 is Stringable
  fun string(): String iso^ => "p".clone()
class T083C126 is T083T[T083P126]
  new create() => None
primitive T083P127 is Stringable
  fun string(): String iso^ => "p".clone()
class T083C127 is T083T[T083P127]
  new create() => None
primitive T083P128 is Stringable
  fun string(): String iso^ => "p".clone()
class T083C128 is T083T[T083P128]
  new create() => None
primitive T083P129 is Stringable
  fun string(): String iso^ => "p".clone()
class T083C129 is T083T[T083P129]
  new create() => None
primitive T083P130 is Stringable
  fun string(): String iso^ => "p".clone()
class T083C130 is T083T[T083P130]
  new create() => None
primitive T083Run
  fun apply(env: Env) =>
    var n: USize = 0
    n = n + T083C1.mk(T083P1)().size()
    n = n + T083C2.mk(T083P2)().size()
    n = n + T083C3.mk(T083P3)().size()
    n = n + T083C4.mk(T083P4)().size()
    n = n + T083C5.mk(T083P5)().size()
    n = n + T083C6.mk(T083P6)().size()
    n = n + T083C7.mk(T083P7)().size()
    n = n + T083C8.mk(T083P8)().size()
    n = n + T083C9.mk(T083P9)().size()
    n = n + T083C10.mk(T083P10)().size()
    n = n + T083C11.mk(T083P11)().size()
    n = n + T083C12.mk(T083P12)().size()
    n = n + T083C13.mk(T083P13)().size()
    n = n + T083C14.mk(T083P14)().size()
    n = n + T083C15.mk(T083P15)().size()
    n = n + T083C16.mk(T083P16)().size()
    n = n + T083C17.mk(T083P17)().size()
    n = n + T083C18.mk(T083P18)().size()
    n = n + T083C19.mk(T083P19)().size()
    n = n + T083C20.mk(T083P20)().size()
    n = n + T083C21.mk(T083P21)().size()
    n = n + T083C22.mk(T083P22)().size()
    n = n + T083C23.mk(T083P23)().size()
    n = n + T083C24.mk(T083P24)().size()
    n = n + T083C25.mk(T083P25)().size()
    n = n + T083C26.mk(T083P26)().size()
    n = n + T083C27.mk(T083P27)().size()
    n = n + T083C28.mk(T083P28)().size()
    n = n + T083C29.mk(T083P29)().size()
    n = n + T083C30.mk(T083P30)().size()
    n = n + T083C31.mk(T083P31)().size()
    n = n + T083C32.mk(T083P32)().size()
    n = n + T083C33.mk(T083P33)().size()
    n = n + T083C34.mk(T083P34)().size()
    n = n + T083C35.mk(T083P35)().size()
    n = n + T083C36.mk(T083P36)().size()
    n = n + T083C37.mk(T083P37)().size()
    n = n + T083C38.mk(T083P38)().size()
    n = n + T083C39.mk(T083P39)().size()
    n = n + T083C40.mk(T083P40)().size()
    n = n + T083C41.mk(T083P41)().size()
    n = n + T083C42.mk(T083P42)().size()
    n = n + T083C43.mk(T083P43)().size()
    n = n + T083C44.mk(T083P44)().size()
    n = n + T083C45.mk(T083P45)().size()
    n = n + T083C46.mk(T083P46)().size()
    n = n + T083C47.mk(T083P47)().size()
    n = n + T083C48.mk(T083P48)().size()
    n = n + T083C49.mk(T083P49)().size()
    n = n + T083C50.mk(T083P50)().size()
    n = n + T083C51.mk(T083P51)().size()
    n = n + T083C52.mk(T083P52)().size()
    n = n + T083C53.mk(T083P53)().size()
    n = n + T083C54.mk(T083P54)().size()
    n = n + T083C55.mk(T083P55)().size()
    n = n + T083C56.mk(T083P56)().size()
    n = n + T083C57.mk(T083P57)().size()
    n = n + T083C58.mk(T083P58)().size()
    n = n + T083C59.mk(T083P59)().size()
    n = n + T083C60.mk(T083P60)().size()
    n = n + T083C61.mk(T083P61)().size()
    n = n + T083C62.mk(T083P62)().size()
    n = n + T083C63.mk(T083P63)().size()
    n = n + T083C64.mk(T083P64)().size()
    n = n + T083C65.mk(T083P65)().size()
    n = n + T083C66.mk(T083P66)().size()
    n = n + T083C67.mk(T083P67)().size()
    n = n + T083C68.mk(T083P68)().size()
    n = n + T083C69.mk(T083P69)().size()
    n = n + T083C70.mk(T083P70)().size()
    n = n + T083C71.mk(T083P71)().size()
    n = n + T083C72.mk(T083P72)().size()
    n = n + T083C73.mk(T083P73)().size()
    n = n + T083C74.mk(T083P74)().size()
    n = n + T083C75.mk(T083P75)().size()
    n = n + T083C76.mk(T083P76)().size()
    n = n + T083C77.mk(T083P77)().size()
    n = n + T083C78.mk(T083P78)().size()
    n = n + T083C79.mk(T083P79)().size()
    n = n + T083C80.mk(T083P80)().size()
    n = n + T083C81.mk(T083P81)().size()
    n = n + T083C82.mk(T083P82)().size()
    n = n + T083C83.mk(T083P83)().size()
    n = n + T083C84.mk(T083P84)().size()
    n = n + T083C85.mk(T083P85)().size()
    n = n + T083C86.mk(T083P86)().size()
    n = n + T083C87.mk(T083P87)().size()
    n = n + T083C88.mk(T083P88)().size()
    n = n + T083C89.mk(T083P89)().size()
    n = n + T083C90.mk(T083P90)().size()
    n = n + T083C91.mk(T083P91)().size()
    n = n + T083C92.mk(T083P92)().size()
    n = n + T083C93.mk(T083P93)().size()
    n = n + T083C94.mk(T083P94)().size()
    n = n + T083C95.mk(T083P95)().size()
    n = n + T083C96.mk(T083P96)().size()
    n = n + T083C97.mk(T083P97)().size()
    n = n + T083C98.mk(T083P98)().size()
    n = n + T083C99.mk(T083P99)().size()
    n = n + T083C100.mk(T083P100)().size()
    n = n + T083C101.mk(T083P101)().size()
    n = n + T083C102.mk(T083P102)().size()
    n = n + T083C103.mk(T083P103)().size()
    n = n + T083C104.mk(T083P104)().size()
    n = n + T083C105.mk(T083P105)().size()
    n = n + T083C106.mk(T083P106)().size()
    n = n + T083C107.mk(T083P107)().size()
    n = n + T083C108.mk(T083P108)().size()
    n = n + T083C109.mk(T083P109)().size()
    n = n + T083C110.mk(T083P110)().size()
    n = n + T083C111.mk(T083P111)().size()
    n = n + T083C112.mk(T083P112)().size()
    n = n + T083C113.mk(T083P113)().size()
    n = n + T083C114.mk(T083P114)().size()
    n = n + T083C115.mk(T083P115)().size()
    n = n + T083C116.mk(T083P116)().size()
    n = n + T083C117.mk(T083P117)().size()
    n = n + T083C118.mk(T083P118)().size()
    n = n + T083C119.mk(T083P119)().size()
    n = n + T083C120.mk(T083P120)().size()
    n = n + T083C121.mk(T083P121)().size()
    n = n + T083C122.mk(T083P122)().size()
    n = n + T083C123.mk(T083P123)().size()
    n = n + T083C124.mk(T083P124)().size()
    n = n + T083C125.mk(T083P125)().size()
    n = n + T083C126.mk(T083P126)().size()
    n = n + T083C127.mk(T083P127)().size()
    n = n + T083C128.mk(T083P128)().size()
    n = n + T083C129.mk(T083P129)().size()
    n = n + T083C130.mk(T083P130)().size()
    _P(env,
      "trait-literal-lambda-in-default-inherited-by-130-classes",
      n.string())

trait T131T0
  fun f(): U8 => 0
trait T131A1 is T131T0
trait T131B1 is T131T0
trait T131A2 is (T131A1 & T131B1)
trait T131B2 is (T131A1 & T131B1)
trait T131A3 is (T131A2 & T131B2)
trait T131B3 is (T131A2 & T131B2)
trait T131A4 is (T131A3 & T131B3)
trait T131B4 is (T131A3 & T131B3)
trait T131A5 is (T131A4 & T131B4)
trait T131B5 is (T131A4 & T131B4)
trait T131A6 is (T131A5 & T131B5)
trait T131B6 is (T131A5 & T131B5)
trait T131A7 is (T131A6 & T131B6)
trait T131B7 is (T131A6 & T131B6)
trait T131A8 is (T131A7 & T131B7)
trait T131B8 is (T131A7 & T131B7)
trait T131A9 is (T131A8 & T131B8)
trait T131B9 is (T131A8 & T131B8)
trait T131A10 is (T131A9 & T131B9)
trait T131B10 is (T131A9 & T131B9)
trait T131A11 is (T131A10 & T131B10)
trait T131B11 is (T131A10 & T131B10)
trait T131A12 is (T131A11 & T131B11)
trait T131B12 is (T131A11 & T131B11)
trait T131A13 is (T131A12 & T131B12)
trait T131B13 is (T131A12 & T131B12)
trait T131A14 is (T131A13 & T131B13)
trait T131B14 is (T131A13 & T131B13)
trait T131A15 is (T131A14 & T131B14)
trait T131B15 is (T131A14 & T131B14)
trait T131A16 is (T131A15 & T131B15)
trait T131B16 is (T131A15 & T131B15)
trait T131A17 is (T131A16 & T131B16)
trait T131B17 is (T131A16 & T131B16)
trait T131A18 is (T131A17 & T131B17)
trait T131B18 is (T131A17 & T131B17)
trait T131A19 is (T131A18 & T131B18)
trait T131B19 is (T131A18 & T131B18)
trait T131A20 is (T131A19 & T131B19)
trait T131B20 is (T131A19 & T131B19)
trait T131A21 is (T131A20 & T131B20)
trait T131B21 is (T131A20 & T131B20)
trait T131A22 is (T131A21 & T131B21)
trait T131B22 is (T131A21 & T131B21)
trait T131A23 is (T131A22 & T131B22)
trait T131B23 is (T131A22 & T131B22)
trait T131A24 is (T131A23 & T131B23)
trait T131B24 is (T131A23 & T131B23)
trait T131A25 is (T131A24 & T131B24)
trait T131B25 is (T131A24 & T131B24)
trait T131A26 is (T131A25 & T131B25)
trait T131B26 is (T131A25 & T131B25)
trait T131A27 is (T131A26 & T131B26)
trait T131B27 is (T131A26 & T131B26)
trait T131A28 is (T131A27 & T131B27)
trait T131B28 is (T131A27 & T131B27)
trait T131A29 is (T131A28 & T131B28)
trait T131B29 is (T131A28 & T131B28)
trait T131A30 is (T131A29 & T131B29)
trait T131B30 is (T131A29 & T131B29)
trait T131A31 is (T131A30 & T131B30)
trait T131B31 is (T131A30 & T131B30)
trait T131A32 is (T131A31 & T131B31)
trait T131B32 is (T131A31 & T131B31)
trait T131A33 is (T131A32 & T131B32)
trait T131B33 is (T131A32 & T131B32)
trait T131A34 is (T131A33 & T131B33)
trait T131B34 is (T131A33 & T131B33)
trait T131A35 is (T131A34 & T131B34)
trait T131B35 is (T131A34 & T131B34)
trait T131A36 is (T131A35 & T131B35)
trait T131B36 is (T131A35 & T131B35)
trait T131A37 is (T131A36 & T131B36)
trait T131B37 is (T131A36 & T131B36)
trait T131A38 is (T131A37 & T131B37)
trait T131B38 is (T131A37 & T131B37)
trait T131A39 is (T131A38 & T131B38)
trait T131B39 is (T131A38 & T131B38)
trait T131A40 is (T131A39 & T131B39)
trait T131B40 is (T131A39 & T131B39)
trait T131A41 is (T131A40 & T131B40)
trait T131B41 is (T131A40 & T131B40)
trait T131A42 is (T131A41 & T131B41)
trait T131B42 is (T131A41 & T131B41)
trait T131Top
  fun make(): T131A42 val => object val is T131A42 end
class T131C is T131Top
  new create() => None
primitive T131Run
  fun apply(env: Env) => _P(env,
    "trait-literal-provides-forty-two-level-diamond",
    T131C.make().f().string())

trait T137T[A: Any val]
  fun depth(): USize =>
    iftype A <: U8 then
      // one level of wrapping: only taken when A is U8
      let inner: T137T[Array[A] val] = object ref is T137T[Array[A] val] end
      1 + inner.depth()
    else
      0
    end

class T137C is T137T[U8]

primitive T137Run
  fun apply(env: Env) =>
    _P(env,
      "trait-literal-recursive-growth-stopped-by-iftype",
      T137C.depth().string())

trait T154T0[A: Any val]
  fun name(): String => "t0"
  fun fa(): T154T1[(A, U8)] val => object val is T154T1[(A, U8)] end
  fun fb(): T154T1[(A, U16)] val => object val is T154T1[(A, U16)] end
trait T154T1[A: Any val]
  fun name(): String => "t1"
  fun fa(): T154T2[(A, U8)] val => object val is T154T2[(A, U8)] end
  fun fb(): T154T2[(A, U16)] val => object val is T154T2[(A, U16)] end
trait T154T2[A: Any val]
  fun name(): String => "t2"
  fun fa(): T154T3[(A, U8)] val => object val is T154T3[(A, U8)] end
  fun fb(): T154T3[(A, U16)] val => object val is T154T3[(A, U16)] end
trait T154T3[A: Any val]
  fun name(): String => "t3"
  fun fa(): T154T4[(A, U8)] val => object val is T154T4[(A, U8)] end
  fun fb(): T154T4[(A, U16)] val => object val is T154T4[(A, U16)] end
trait T154T4[A: Any val]
  fun name(): String => "t4"
  fun fa(): T154T5[(A, U8)] val => object val is T154T5[(A, U8)] end
  fun fb(): T154T5[(A, U16)] val => object val is T154T5[(A, U16)] end
trait T154T5[A: Any val]
  fun name(): String => "t5"
  fun fa(): T154T6[(A, U8)] val => object val is T154T6[(A, U8)] end
  fun fb(): T154T6[(A, U16)] val => object val is T154T6[(A, U16)] end
trait T154T6[A: Any val]
  fun name(): String => "t6"
  fun fa(): T154T7[(A, U8)] val => object val is T154T7[(A, U8)] end
  fun fb(): T154T7[(A, U16)] val => object val is T154T7[(A, U16)] end
trait T154T7[A: Any val]
  fun name(): String => "t7"
  fun fa(): T154T8[(A, U8)] val => object val is T154T8[(A, U8)] end
  fun fb(): T154T8[(A, U16)] val => object val is T154T8[(A, U16)] end
trait T154T8[A: Any val]
  fun name(): String => "t8"
class val T154C is T154T0[U32]
  new val create() => None
primitive T154Run
  fun apply(env: Env) =>
    _P(env,
      "trait-literal-tuple-growing-chain-eight-traits",
      T154C.fa().fb().name())

trait T155T0[A: Any val]
  fun name(): String => "t0"
  fun fa(): T155T1[(A, U8)] val => object val is T155T1[(A, U8)] end
  fun fb(): T155T1[(A, U16)] val => object val is T155T1[(A, U16)] end
trait T155T1[A: Any val]
  fun name(): String => "t1"
  fun fa(): T155T2[(A, U8)] val => object val is T155T2[(A, U8)] end
  fun fb(): T155T2[(A, U16)] val => object val is T155T2[(A, U16)] end
trait T155T2[A: Any val]
  fun name(): String => "t2"
  fun fa(): T155T3[(A, U8)] val => object val is T155T3[(A, U8)] end
  fun fb(): T155T3[(A, U16)] val => object val is T155T3[(A, U16)] end
trait T155T3[A: Any val]
  fun name(): String => "t3"
  fun fa(): T155T4[(A, U8)] val => object val is T155T4[(A, U8)] end
  fun fb(): T155T4[(A, U16)] val => object val is T155T4[(A, U16)] end
trait T155T4[A: Any val]
  fun name(): String => "t4"
class val T155C is T155T0[U32]
  new val create() => None
primitive T155Run
  fun apply(env: Env) =>
    _P(env,
      "trait-literal-tuple-growing-chain-four-traits",
      T155C.fa().fb().name())

trait T156T0[A: Any val]
  fun name(): String => "t0"
  fun fa(): T156T1[(A, U8)] val => object val is T156T1[(A, U8)] end
  fun fb(): T156T1[(A, U16)] val => object val is T156T1[(A, U16)] end
trait T156T1[A: Any val]
  fun name(): String => "t1"
  fun fa(): T156T2[(A, U8)] val => object val is T156T2[(A, U8)] end
  fun fb(): T156T2[(A, U16)] val => object val is T156T2[(A, U16)] end
trait T156T2[A: Any val]
  fun name(): String => "t2"
  fun fa(): T156T3[(A, U8)] val => object val is T156T3[(A, U8)] end
  fun fb(): T156T3[(A, U16)] val => object val is T156T3[(A, U16)] end
trait T156T3[A: Any val]
  fun name(): String => "t3"
  fun fa(): T156T4[(A, U8)] val => object val is T156T4[(A, U8)] end
  fun fb(): T156T4[(A, U16)] val => object val is T156T4[(A, U16)] end
trait T156T4[A: Any val]
  fun name(): String => "t4"
  fun fa(): T156T5[(A, U8)] val => object val is T156T5[(A, U8)] end
  fun fb(): T156T5[(A, U16)] val => object val is T156T5[(A, U16)] end
trait T156T5[A: Any val]
  fun name(): String => "t5"
  fun fa(): T156T6[(A, U8)] val => object val is T156T6[(A, U8)] end
  fun fb(): T156T6[(A, U16)] val => object val is T156T6[(A, U16)] end
trait T156T6[A: Any val]
  fun name(): String => "t6"
  fun fa(): T156T7[(A, U8)] val => object val is T156T7[(A, U8)] end
  fun fb(): T156T7[(A, U16)] val => object val is T156T7[(A, U16)] end
trait T156T7[A: Any val]
  fun name(): String => "t7"
  fun fa(): T156T8[(A, U8)] val => object val is T156T8[(A, U8)] end
  fun fb(): T156T8[(A, U16)] val => object val is T156T8[(A, U16)] end
trait T156T8[A: Any val]
  fun name(): String => "t8"
  fun fa(): T156T9[(A, U8)] val => object val is T156T9[(A, U8)] end
  fun fb(): T156T9[(A, U16)] val => object val is T156T9[(A, U16)] end
trait T156T9[A: Any val]
  fun name(): String => "t9"
  fun fa(): T156T10[(A, U8)] val => object val is T156T10[(A, U8)] end
  fun fb(): T156T10[(A, U16)] val => object val is T156T10[(A, U16)] end
trait T156T10[A: Any val]
  fun name(): String => "t10"
  fun fa(): T156T11[(A, U8)] val => object val is T156T11[(A, U8)] end
  fun fb(): T156T11[(A, U16)] val => object val is T156T11[(A, U16)] end
trait T156T11[A: Any val]
  fun name(): String => "t11"
  fun fa(): T156T12[(A, U8)] val => object val is T156T12[(A, U8)] end
  fun fb(): T156T12[(A, U16)] val => object val is T156T12[(A, U16)] end
trait T156T12[A: Any val]
  fun name(): String => "t12"
  fun fa(): T156T13[(A, U8)] val => object val is T156T13[(A, U8)] end
  fun fb(): T156T13[(A, U16)] val => object val is T156T13[(A, U16)] end
trait T156T13[A: Any val]
  fun name(): String => "t13"
  fun fa(): T156T14[(A, U8)] val => object val is T156T14[(A, U8)] end
  fun fb(): T156T14[(A, U16)] val => object val is T156T14[(A, U16)] end
trait T156T14[A: Any val]
  fun name(): String => "t14"
  fun fa(): T156T15[(A, U8)] val => object val is T156T15[(A, U8)] end
  fun fb(): T156T15[(A, U16)] val => object val is T156T15[(A, U16)] end
trait T156T15[A: Any val]
  fun name(): String => "t15"
  fun fa(): T156T16[(A, U8)] val => object val is T156T16[(A, U8)] end
  fun fb(): T156T16[(A, U16)] val => object val is T156T16[(A, U16)] end
trait T156T16[A: Any val]
  fun name(): String => "t16"
class val T156C is T156T0[U32]
  new val create() => None
primitive T156Run
  fun apply(env: Env) =>
    _P(env,
      "trait-literal-tuple-growing-chain-sixteen-traits",
      T156C.fa().fb().name())

trait T157T0[A: Any val]
  fun name(): String => "t0"
  fun fa(): T157T1[(A, U8)] val => object val is T157T1[(A, U8)] end
  fun fb(): T157T1[(A, U16)] val => object val is T157T1[(A, U16)] end
trait T157T1[A: Any val]
  fun name(): String => "t1"
  fun fa(): T157T2[(A, U8)] val => object val is T157T2[(A, U8)] end
  fun fb(): T157T2[(A, U16)] val => object val is T157T2[(A, U16)] end
trait T157T2[A: Any val]
  fun name(): String => "t2"
  fun fa(): T157T3[(A, U8)] val => object val is T157T3[(A, U8)] end
  fun fb(): T157T3[(A, U16)] val => object val is T157T3[(A, U16)] end
trait T157T3[A: Any val]
  fun name(): String => "t3"
  fun fa(): T157T4[(A, U8)] val => object val is T157T4[(A, U8)] end
  fun fb(): T157T4[(A, U16)] val => object val is T157T4[(A, U16)] end
trait T157T4[A: Any val]
  fun name(): String => "t4"
  fun fa(): T157T5[(A, U8)] val => object val is T157T5[(A, U8)] end
  fun fb(): T157T5[(A, U16)] val => object val is T157T5[(A, U16)] end
trait T157T5[A: Any val]
  fun name(): String => "t5"
  fun fa(): T157T6[(A, U8)] val => object val is T157T6[(A, U8)] end
  fun fb(): T157T6[(A, U16)] val => object val is T157T6[(A, U16)] end
trait T157T6[A: Any val]
  fun name(): String => "t6"
  fun fa(): T157T7[(A, U8)] val => object val is T157T7[(A, U8)] end
  fun fb(): T157T7[(A, U16)] val => object val is T157T7[(A, U16)] end
trait T157T7[A: Any val]
  fun name(): String => "t7"
  fun fa(): T157T8[(A, U8)] val => object val is T157T8[(A, U8)] end
  fun fb(): T157T8[(A, U16)] val => object val is T157T8[(A, U16)] end
trait T157T8[A: Any val]
  fun name(): String => "t8"
  fun fa(): T157T9[(A, U8)] val => object val is T157T9[(A, U8)] end
  fun fb(): T157T9[(A, U16)] val => object val is T157T9[(A, U16)] end
trait T157T9[A: Any val]
  fun name(): String => "t9"
  fun fa(): T157T10[(A, U8)] val => object val is T157T10[(A, U8)] end
  fun fb(): T157T10[(A, U16)] val => object val is T157T10[(A, U16)] end
trait T157T10[A: Any val]
  fun name(): String => "t10"
  fun fa(): T157T11[(A, U8)] val => object val is T157T11[(A, U8)] end
  fun fb(): T157T11[(A, U16)] val => object val is T157T11[(A, U16)] end
trait T157T11[A: Any val]
  fun name(): String => "t11"
  fun fa(): T157T12[(A, U8)] val => object val is T157T12[(A, U8)] end
  fun fb(): T157T12[(A, U16)] val => object val is T157T12[(A, U16)] end
trait T157T12[A: Any val]
  fun name(): String => "t12"
class val T157C is T157T0[U32]
  new val create() => None
primitive T157Run
  fun apply(env: Env) =>
    _P(env,
      "trait-literal-tuple-growing-chain-twelve-traits",
      T157C.fa().fb().name())

primitive T163P0
primitive T163P1
primitive T163P2
primitive T163P3
primitive T163P4
primitive T163P5
primitive T163P6
primitive T163P7
primitive T163P8
primitive T163P9
primitive T163P10
primitive T163P11
primitive T163P12
primitive T163P13
primitive T163P14
primitive T163P15
trait T163T[A0: Any val, A1: Any val, A2: Any val, A3: Any val, A4: Any val, A5: Any val, A6: Any val, A7: Any val, A8: Any val, A9: Any val, A10: Any val, A11: Any val, A12: Any val, A13: Any val, A14: Any val, A15: Any val]
  fun name(): String => "t"
  fun rot(): T163T[A1, A2, A3, A4, A5, A6, A0, A8, A9, A10, A11, A12, A13, A14, A15, A7] val => object val is T163T[A1, A2, A3, A4, A5, A6, A0, A8, A9, A10, A11, A12, A13, A14, A15, A7] end
class T163C is T163T[T163P0, T163P1, T163P2, T163P3, T163P4, T163P5, T163P6, T163P7, T163P8, T163P9, T163P10, T163P11, T163P12, T163P13, T163P14, T163P15]
  new create() => None
primitive T163Run
  fun apply(env: Env) => _P(env,
    "trait-literal-type-argument-reordering-of-order-63",
    T163C.rot().rot().name())

primitive T164P0
primitive T164P1
primitive T164P2
primitive T164P3
primitive T164P4
primitive T164P5
primitive T164P6
primitive T164P7
primitive T164P8
primitive T164P9
primitive T164P10
primitive T164P11
primitive T164P12
primitive T164P13
primitive T164P14
primitive T164P15
primitive T164P16
primitive T164P17
primitive T164P18
primitive T164P19
primitive T164P20
primitive T164P21
primitive T164P22
primitive T164P23
primitive T164P24
primitive T164P25
primitive T164P26
primitive T164P27
primitive T164P28
primitive T164P29
primitive T164P30
primitive T164P31
primitive T164P32
primitive T164P33
primitive T164P34
primitive T164P35
primitive T164P36
primitive T164P37
primitive T164P38
primitive T164P39
primitive T164P40
primitive T164P41
primitive T164P42
primitive T164P43
primitive T164P44
primitive T164P45
primitive T164P46
primitive T164P47
primitive T164P48
primitive T164P49
primitive T164P50
primitive T164P51
primitive T164P52
primitive T164P53
primitive T164P54
primitive T164P55
primitive T164P56
primitive T164P57
primitive T164P58
primitive T164P59
primitive T164P60
primitive T164P61
primitive T164P62
primitive T164P63
trait T164T[A0: Any val, A1: Any val, A2: Any val, A3: Any val, A4: Any val, A5: Any val, A6: Any val, A7: Any val, A8: Any val, A9: Any val, A10: Any val, A11: Any val, A12: Any val, A13: Any val, A14: Any val, A15: Any val, A16: Any val, A17: Any val, A18: Any val, A19: Any val, A20: Any val, A21: Any val, A22: Any val, A23: Any val, A24: Any val, A25: Any val, A26: Any val, A27: Any val, A28: Any val, A29: Any val, A30: Any val, A31: Any val, A32: Any val, A33: Any val, A34: Any val, A35: Any val, A36: Any val, A37: Any val, A38: Any val, A39: Any val, A40: Any val, A41: Any val, A42: Any val, A43: Any val, A44: Any val, A45: Any val, A46: Any val, A47: Any val, A48: Any val, A49: Any val, A50: Any val, A51: Any val, A52: Any val, A53: Any val, A54: Any val, A55: Any val, A56: Any val, A57: Any val, A58: Any val, A59: Any val, A60: Any val, A61: Any val, A62: Any val, A63: Any val]
  fun name(): String => "t"
  fun rot(): T164T[A1, A2, A3, A4, A5, A6, A7, A8, A9, A10, A11, A12, A13, A14, A15, A16, A17, A18, A19, A20, A21, A22, A23, A24, A25, A26, A27, A28, A29, A30, A31, A32, A33, A34, A35, A36, A37, A38, A39, A40, A41, A42, A43, A44, A45, A46, A47, A48, A49, A50, A51, A52, A53, A54, A55, A56, A57, A58, A59, A60, A61, A62, A63, A0] val => object val is T164T[A1, A2, A3, A4, A5, A6, A7, A8, A9, A10, A11, A12, A13, A14, A15, A16, A17, A18, A19, A20, A21, A22, A23, A24, A25, A26, A27, A28, A29, A30, A31, A32, A33, A34, A35, A36, A37, A38, A39, A40, A41, A42, A43, A44, A45, A46, A47, A48, A49, A50, A51, A52, A53, A54, A55, A56, A57, A58, A59, A60, A61, A62, A63, A0] end
class T164C is T164T[T164P0, T164P1, T164P2, T164P3, T164P4, T164P5, T164P6, T164P7, T164P8, T164P9, T164P10, T164P11, T164P12, T164P13, T164P14, T164P15, T164P16, T164P17, T164P18, T164P19, T164P20, T164P21, T164P22, T164P23, T164P24, T164P25, T164P26, T164P27, T164P28, T164P29, T164P30, T164P31, T164P32, T164P33, T164P34, T164P35, T164P36, T164P37, T164P38, T164P39, T164P40, T164P41, T164P42, T164P43, T164P44, T164P45, T164P46, T164P47, T164P48, T164P49, T164P50, T164P51, T164P52, T164P53, T164P54, T164P55, T164P56, T164P57, T164P58, T164P59, T164P60, T164P61, T164P62, T164P63]
  new create() => None
primitive T164Run
  fun apply(env: Env) => _P(env,
    "trait-literal-type-argument-reordering-of-order-64",
    T164C.rot().rot().name())

primitive T165P0
primitive T165P1
primitive T165P2
primitive T165P3
primitive T165P4
primitive T165P5
primitive T165P6
primitive T165P7
primitive T165P8
primitive T165P9
primitive T165P10
primitive T165P11
primitive T165P12
primitive T165P13
primitive T165P14
primitive T165P15
primitive T165P16
primitive T165P17
trait T165T[A0: Any val, A1: Any val, A2: Any val, A3: Any val, A4: Any val, A5: Any val, A6: Any val, A7: Any val, A8: Any val, A9: Any val, A10: Any val, A11: Any val, A12: Any val, A13: Any val, A14: Any val, A15: Any val, A16: Any val, A17: Any val]
  fun name(): String => "t"
  fun rot(): T165T[A1, A2, A3, A4, A0, A6, A7, A8, A9, A10, A11, A12, A13, A14, A15, A16, A17, A5] val => object val is T165T[A1, A2, A3, A4, A0, A6, A7, A8, A9, A10, A11, A12, A13, A14, A15, A16, A17, A5] end
class T165C is T165T[T165P0, T165P1, T165P2, T165P3, T165P4, T165P5, T165P6, T165P7, T165P8, T165P9, T165P10, T165P11, T165P12, T165P13, T165P14, T165P15, T165P16, T165P17]
  new create() => None
primitive T165Run
  fun apply(env: Env) => _P(env,
    "trait-literal-type-argument-reordering-of-order-65",
    T165C.rot().rot().name())

primitive T166P0
primitive T166P1
primitive T166P2
primitive T166P3
primitive T166P4
primitive T166P5
primitive T166P6
primitive T166P7
primitive T166P8
primitive T166P9
primitive T166P10
primitive T166P11
primitive T166P12
primitive T166P13
trait T166T[A0: Any val, A1: Any val, A2: Any val, A3: Any val, A4: Any val, A5: Any val, A6: Any val, A7: Any val, A8: Any val, A9: Any val, A10: Any val, A11: Any val, A12: Any val, A13: Any val]
  fun name(): String => "t"
  fun rot(): T166T[A1, A0, A3, A4, A5, A6, A2, A8, A9, A10, A11, A12, A13, A7] val => object val is T166T[A1, A0, A3, A4, A5, A6, A2, A8, A9, A10, A11, A12, A13, A7] end
class T166C is T166T[T166P0, T166P1, T166P2, T166P3, T166P4, T166P5, T166P6, T166P7, T166P8, T166P9, T166P10, T166P11, T166P12, T166P13]
  new create() => None
primitive T166Run
  fun apply(env: Env) => _P(env,
    "trait-literal-type-argument-reordering-of-order-70",
    T166C.rot().rot().name())

trait T168T[A: Any val]
  fun n(): String => "n"
  fun m(): T168T[Array[A] val] val => object val is T168T[Array[A] val] end
  fun deep(): String => m().deep()
class T168C is T168T[U8]
primitive T168Run
  fun apply(env: Env) => _P(env,
    "trait-literal-unbounded-growth-in-uncalled-method-compiles",
    T168C.n())
