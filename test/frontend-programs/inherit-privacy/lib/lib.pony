primitive _P01Priv
  fun v(): U8 => 7
  fun _w(): U8 => 8

trait P01T0
  fun g(x: U8 = _P01Priv.v()): U8

trait P01T1
  fun p(x: U8 = _P01Priv.v()): U8 => x
  fun q(x: U8 = _P01Priv._w()): U8 => x

primitive _P04H
  fun v(): U8 => 7
primitive P04Pub
  fun f(x: U8 = _P04H.v()): U8 => x

primitive _P05H
  fun name(): String => "lib._H"
trait P05T
  fun p(x: String = _P05H.name()): String => x

interface P07HasS
  fun s(): String
primitive _P07S
  fun s(): String => "lib._S"
class val P07Box[X: P07HasS val = _P07S]
  let v: X
  new val create(v': X) => v = v'
  fun get(): X => v
primitive P07MakeBox
  fun apply(): P07Box => P07Box(_P07S)
interface P07Getter
  fun get(): P07HasS val
trait P07T[A: P07Getter val]
  fun bar(a: A): String => a.get().s()

interface P08HasName
  fun name(): String
primitive _P08H
  fun name(): String => "lib._H"
type P08PubH is _P08H
primitive P08MakeH
  fun apply(): P08PubH => _P08H
trait P08Foo[A: Any val]
  fun f(x: A): String =>
    iftype A <: P08HasName val then x.name() else "none" end

interface P09HasName
  fun name(): String
primitive _P09H
  fun name(): String => "lib._H"
type P09PubH is _P09H
primitive P09MakeH
  fun apply(): P09PubH => _P09H
trait P09Foo[A: Any val]
  fun f(x: A): String =>
    iftype A <: P09HasName val then x.name() else "none" end
trait P09FooH is P09Foo[_P09H]

primitive _P10H
  fun name(): String => "lib helper"
trait P10Foo
  fun describe(): String => _P10H.name()
  fun mk(): _P10H => _P10H
  fun d2(): String => mk().name()

primitive _P11X
  fun x(): String => "lib._X"
primitive P11Lib
  fun make(): _P11X => _P11X
trait P11T
  fun bar(): String => P11Lib.make().x()

trait P12T
  fun foo(): Stringable
  fun bar(): String => foo().string()
  fun baz(): String => this.foo().string()

primitive _P13Helper
  fun name(): String => "lib._Helper"
trait P13Foo
  fun describe(): String => _P13Helper.name()

interface P14Maker
  fun make(): Stringable
trait P14T[A: P14Maker val]
  fun bar(a: A): String => a.make().string()

interface P15HasName
  fun name(): String
primitive _P15H
  fun name(): String => "lib._H"
type P15PubH is _P15H
primitive P15MakeH
  fun apply(): P15PubH => _P15H
trait P15Foo[A: P15HasName val]
  fun f(x: A): String => _P15H.name()

class _P16Helper
  new create() => None
  fun name(): String => "lib._Helper"
trait P16Foo
  fun make(): String =>
    let f = _P16Helper~create()
    f().name()

trait P17T
  fun g(): String
  fun f(): String =>
    let me = this
    let arr = [this; me]
    let t = (this, me)
    let lam = {(x: String): String => x + "!"}
    me.g() + arr.size().string() + t._1.g() + lam(this.g())

trait P18HasSecret
  fun _secret(): String

trait P18Foo[A: P18HasSecret val]
  fun f(a: A): String => a._secret()

interface val P20HasY
  fun y(): String
trait P20T
  fun foo(): P20HasY val
  fun bar(): String => foo().y()

primitive _P21L
  fun x(): String => "lib._L"
trait P21T
  fun foo(): _P21L => _P21L
  fun bar(): String => foo().x()

trait P22Foo
  fun make(): String =>
    let f = {(): String => _P22Helper.name()}
    f()

primitive _P22Helper
  fun name(): String => "lib._Helper"

interface P23HasName
  fun name(): String
primitive _P23H
  fun name(): String => "lib._H"
type P23PubH is _P23H
primitive P23MakeH
  fun apply(): P23PubH => _P23H
trait P23Foo[A: P23HasName val]
  fun f(x: A): String =>
    let g = {(): String => x.name()}
    g()

interface P24HasName
  fun name(): String
primitive _P24H
  fun name(): String => "lib._H"
type P24PubH is _P24H
primitive P24MakeH
  fun apply(): P24PubH => _P24H
trait P24Foo[A: P24HasName val]
  fun f(x: A): String =>
    let g = {(): String => x.name()}
    g()
trait P24FooH is P24Foo[_P24H]

trait P25CounterIncrementer
  fun _current_counter_value(): U64
  fun ref _set_counter_value(v: U64)
  fun ref increment_counter() =>
    let v = _current_counter_value() + 1
    _set_counter_value(v)

interface val P26Show
  fun show(): String
trait P26Named
  fun name(): String
  fun val m(): P26Show =>
    let me = this
    object val is P26Show fun show(): String => "show " + me.name() end

interface P27HasName
  fun name(): String
trait P27Show
  fun show(): String
trait P27Foo[A: P27HasName val]
  fun g(x: A): P27Show val => object val is P27Show fun show(): String => x.name() end

interface P28HasName
  fun name(): String
primitive _P28H
  fun name(): String => "lib._H"
type P28PubH is _P28H
primitive P28MakeH
  fun apply(): P28PubH => _P28H
trait P28Foo[A: P28HasName val]
  fun f(x: A): String =>
    let g = {()(x): String => {(): String => x.name()}()}
    g()

interface P29HasName
  fun name(): String
primitive _P29H
  fun name(): String => "lib._H"
type P29PubH is _P29H
primitive P29MakeH
  fun apply(): P29PubH => _P29H
trait P29Foo[A: P29HasName val]
  fun f(x: A): String =>
    let g = {()(x): String => {(): String => x.name()}()}
    g()
trait P29FooH is P29Foo[_P29H]

primitive _P31H is Stringable
  fun string(): String iso^ => "lib._H".clone()
type P31PubH is _P31H
primitive P31MakeH
  fun apply(): P31PubH => _P31H
trait P31T
  fun foo(): Stringable
  fun bar(): String => foo().string()

primitive _P32L
  fun x(): String => "lib._L"
type P32PubL is _P32L
primitive P32MakeL
  fun apply(): P32PubL => _P32L
trait P32T
  fun foo(): _P32L => _P32L
  fun bar(): String => foo().x()

interface P33HasName
  fun name(): String
primitive _P33H
  fun name(): String => "lib._H"
type P33PubH is _P33H
primitive P33MakeH
  fun apply(): P33PubH => _P33H
class val P33Wrap[A: P33HasName val] is P33HasName
  let a: A
  new val create(a': A) => a = a'
  fun name(): String => "w(" + a.name() + ")"
class val P33Box[A: P33HasName val]
  let a: A
  new val create(a': A) => a = a'
  fun show(): String => a.name()
trait P33Foo[A: P33HasName val]
  fun show(): String => "foo"
  fun g(x: A): P33Foo[P33Wrap[A]] val => object val is P33Foo[P33Wrap[A]] fun show(): String => x.name() end

interface P34HasName
  fun name(): String
primitive _P34H
  fun name(): String => "lib._H"
type P34PubH is _P34H
primitive P34MakeH
  fun apply(): P34PubH => _P34H
class val P34Wrap[A: P34HasName val] is P34HasName
  let a: A
  new val create(a': A) => a = a'
  fun name(): String => "w(" + a.name() + ")"
trait P34Foo[A: P34HasName val]
  fun show(): String => "foo"
  fun g(x: A): P34Foo[P34Wrap[A]] val => object val is P34Foo[P34Wrap[A]] fun show(): String => "grown" end

primitive _P35H
  fun name(): String => "lib._H"
type P35PubH is _P35H
trait P35T[A: Any val]
  fun n(): String => "n"
  fun m(): P35T[Array[A] val] val => object val is P35T[Array[A] val] end

trait P36Named
  fun name(): String
  fun val m(): Stringable val =>
    let me = this
    object val is Stringable fun string(): String iso^ => ("show " + me.name()).clone() end

trait P37Foo
  fun _secret(): String => "secret"
  fun d(): String => _secret()

trait P38HasSecret
  fun _secret(): String

trait P38Foo[A: P38HasSecret val]
  fun f(a: A): String => a._secret()

primitive P38G
  fun g[A: P38HasSecret val](a: A): String => a._secret()

interface P40HasY
  fun y(): String
interface P40Getter
  fun get(): P40HasY val
trait P40T[A: P40Getter val]
  fun bar(a: A): String => a.get().y()

interface P42HasName
  fun name(): String
primitive _P42H
  fun name(): String => "lib._H"
type P42PubH is _P42H
primitive P42MakeH
  fun apply(): P42PubH => _P42H
class val P42Wrap[A: P42HasName val] is P42HasName
  let a: A
  new val create(a': A) => a = a'
  fun name(): String => "w(" + a.name() + ")"
class val P42Box[A: P42HasName val]
  let a: A
  new val create(a': A) => a = a'
  fun show(): String => a.name()
trait P42Foo[A: P42HasName val]
  fun show(): String => "foo"
  fun g(x: A): P42Foo[P42Wrap[A]] val => object val is P42Foo[P42Wrap[A]] fun show(): String => x.name() end

interface P43HasY
  fun y(): String
trait P43S[B: P43HasY val]
  fun bar(a: B): String
trait P43T2[A: P43HasY val] is P43S[A]
  fun bar(a: A): String => a.y()
trait P43T3[A: P43HasY val] is P43T2[A]
interface P43I2[A: P43HasY val]
  fun baz(a: A): String => a.y()

interface P44HasY
  fun y(): String
trait P44S[B: P44HasY val]
  fun bar(a: B): String
trait P44T2[A: P44HasY val] is P44S[A]
  fun bar(a: A): String => a.y()
trait P44T3[A: P44HasY val] is P44T2[A]
interface P44I2[A: P44HasY val]
  fun baz(a: A): String => a.y()

interface P46HasName
  fun name(): String
primitive _P46H
  fun name(): String => "lib._H"
type P46PubH is _P46H
primitive P46MakeH
  fun apply(): P46PubH => _P46H
trait P46Foo[A: P46HasName val]
  fun show(y: A): String => y.name()

interface P47HasName
  fun name(): String
primitive _P47H
  fun name(): String => "lib._H"
type P47PubH is _P47H
primitive P47MakeH
  fun apply(): P47PubH => _P47H
trait P47Look[A: P47HasName val]
  fun look(y: A): String
trait P47Foo[A: P47HasName val]
  fun g(): P47Look[A] val => object val is P47Look[A] fun look(y: A): String => y.name() end

interface val P48HasName
  fun name(): String
interface val P48GetName
  fun get(): P48HasName val
primitive _P48H
  fun name(): String => "lib._H"
class val P48Wrapper[B: P48HasName val]
  let _b: B
  new val create(b: B) => _b = b
  fun get(): B => _b
type P48PubW is P48Wrapper[_P48H]
primitive P48MakeW
  fun apply(): P48PubW => P48Wrapper[_P48H](_P48H)
trait P48Foo[A: P48GetName val]
  fun f(a: A): String => a.get().name()

interface P49HasName
  fun name(): String
primitive _P49H
  fun name(): String => "lib._H"
type P49PubH is _P49H
primitive P49MakeH
  fun apply(): P49PubH => _P49H
trait P49Foo[A: P49HasName val]
  fun look(y: A): String => "foo"
  fun g(): P49Foo[A] val => object val is P49Foo[A] fun look(y: A): String => y.name() end

interface P50HasName
  fun name(): String
primitive _P50H
  fun name(): String => "lib._H"
type P50PubH is _P50H
primitive P50MakeH
  fun apply(): P50PubH => _P50H
class val P50Wrap[A: P50HasName val] is P50HasName
  let a: A
  new val create(a': A) => a = a'
  fun name(): String => "w(" + a.name() + ")"
class val P50Box[A: P50HasName val]
  let a: A
  new val create(a': A) => a = a'
  fun show(): String => a.name()
trait P50Foo[A: P50HasName val]
  fun show(): String => "foo"
  fun g(x: A): P50Foo[P50Wrap[A]] val => object val is P50Foo[P50Wrap[A]] fun show(): String => x.name() end

interface P51HasName
  fun name(): String
primitive _P51H
  fun name(): String => "lib._H"
type P51PubH is _P51H
primitive P51MakeH
  fun apply(): P51PubH => _P51H
class val P51Wrap[A: P51HasName val] is P51HasName
  let a: A
  new val create(a': A) => a = a'
  fun name(): String => "w(" + a.name() + ")"
class val P51Box[A: P51HasName val]
  let a: A
  new val create(a': A) => a = a'
  fun show(): String => a.name()
trait P51Foo[A: P51HasName val]
  fun show(): String => "foo"
  fun g(x: A): P51Foo[P51Wrap[A]] val =>
    object val is P51Foo[P51Wrap[A]]
      fun show(): String =>
        let xx: A = x
        let f = {(): String => xx.name()} val
        f()
    end

interface P52HasName
  fun name(): String
primitive _P52H
  fun name(): String => "lib._H"
type P52PubH is _P52H
primitive P52MakeH
  fun apply(): P52PubH => _P52H
class val P52Wrap[A: P52HasName val] is P52HasName
  let a: A
  new val create(a': A) => a = a'
  fun name(): String => "w(" + a.name() + ")"
class val P52Box[A: P52HasName val]
  let a: A
  new val create(a': A) => a = a'
  fun show(): String => a.name()
trait P52Foo[A: P52HasName val]
  fun show(): String => "foo"
  fun g(x: A): P52Foo[P52Wrap[A]] val => object val is P52Foo[P52Wrap[A]] fun show(): String => x.name() end

trait P53T[X: Stringable val]
  fun x(): X
  fun s(): String => x().string()
  fun a(v: X): P53T[X] val => object val is P53T[X] fun x(): X => v end
  fun b(v: X): P53T[X] val => object val is P53T[X] fun x(): X => v end

interface P55HasName
  fun name(): String
primitive _P55H
  fun name(): String => "lib._H"
type P55PubH is _P55H
primitive P55MakeH
  fun apply(): P55PubH => _P55H

trait P55Foo[A: P55HasName val]
  fun f(x: A): String => x.name()

interface P56HasName
  fun name(): String
primitive _P56H
  fun name(): String => "lib._H"
type P56PubH is _P56H
primitive P56MakeH
  fun apply(): P56PubH => _P56H

trait P56Foo[A: P56HasName val]
  fun f(x: A): String => x.name()
trait P56FooH is P56Foo[_P56H]

primitive _P59Auth

type P59Auth is _P59Auth

primitive P59Lib
  fun privileged(a: P59Auth): String => "privileged action done"

interface P60HasY
  fun y(): String
interface P60Getter
  fun get(): P60HasY val
trait P60T[A: P60Getter val]
  fun bar(a: A): String => a.get().y()

interface P61HasY
  fun y(): String
interface P61Getter
  fun get(): P61HasY val
trait P61T[A: P61Getter val]
  fun bar(a: A): String => a.get().y()

interface P62HasY
  fun y(): String
interface P62Getter
  fun get(): P62HasY val
trait P62T[A: P62Getter val]
  fun bar(a: A): String => a.get().y()

interface P63HasY
  fun y(): String
interface P63Getter
  fun get(): P63HasY val
trait P63T[A: P63Getter val]
  fun bar(a: A): String => a.get().y()

interface P64HasY
  fun y(): String
interface P64Getter
  fun get(): P64HasY val
trait P64T[A: P64Getter val]
  fun bar(a: A): String => a.get().y()

interface P65HasName
  fun name(): String
interface P65GetName
  fun get(): P65HasName val
primitive _P65H
  fun name(): String => "lib._H"
type P65PubH is _P65H
primitive P65MakeH
  fun apply(): P65PubH => _P65H
class val P65Box[B: P65HasName val]
  let _b: B
  new val create(b: B) => _b = b
  fun get(): B => _b
trait P65Foo[A: P65GetName val]
  fun f(a: A): String => a.get().name()
trait P65Mid[X: P65HasName val] is P65Foo[P65Box[X]]

interface P66HasName
  fun name(): String
interface P66GetName
  fun get(): P66HasName val
primitive _P66H
  fun name(): String => "lib._H"
type P66PubH is _P66H
primitive P66MakeH
  fun apply(): P66PubH => _P66H
class val P66Box[B: P66HasName val]
  let _b: B
  new val create(b: B) => _b = b
  fun get(): B => _b
trait P66Foo[A: P66GetName val]
  fun f(a: A): String => a.get().name()
trait P66Mid[X: P66HasName val] is P66Foo[P66Box[X]]
trait P66FooBH is P66Foo[P66Box[_P66H]]

primitive _P67H
  fun name(): String => "lib helper"
trait P67Foo
  fun describe(): String => _P67H.name()
  fun mk(): _P67H => _P67H
  fun d2(): String => mk().name()

interface val P68HasName
  fun name(): String
interface val P68GetName
  fun get(): P68HasName val
primitive _P68H
  fun name(): String => "lib._H"
class val P68Wrapper[B: P68HasName val]
  let _b: B
  new val create(b: B) => _b = b
  fun get(): B => _b
type P68PubW is P68Wrapper[_P68H]
primitive P68MakeW
  fun apply(): P68PubW => P68Wrapper[_P68H](_P68H)
trait P68Foo[A: P68GetName val]
  fun f(a: A): String => a.get().name()
trait P68FooW is P68Foo[P68Wrapper[_P68H]]

interface P69HasY
  fun y(): String
interface val P69Getter
  fun get(): P69HasY val
trait P69T[A: P69Getter val]
  fun bar(a: A): String => a.get().y()

interface P70HasY
  fun y(): String
interface val P70Getter
  fun get(): P70HasY val
class P70G[A: P70Getter val]
  new create() => None
  fun bar(a: A): String => a.get().y()

primitive _P71H
  fun name(): String => "lib._H"

primitive _P71J
  fun name(): String => "lib._J"

type _P71Inner is _P71H
type P71PubChain is _P71Inner
type P71PubTuple is (_P71J, U8)

primitive P71MakeH
  fun apply(): P71PubChain => _P71H

primitive P71MakeJ
  fun apply(): P71PubTuple => (_P71J, 1)

interface P72HasName
  fun name(): String
interface P72GetName
  fun get(): P72HasName val
primitive _P72H
  fun name(): String => "lib._H"
type P72PubH is _P72H
primitive P72MakeH
  fun apply(): P72PubH => _P72H
class val P72Box[B: P72HasName val]
  let _b: B
  new val create(b: B) => _b = b
  fun get(): B => _b
trait P72Foo[A: P72GetName val]
  fun f(a: A): String => a.get().name()
trait P72Mid[X: P72HasName val] is P72Foo[P72Box[X]]

interface P73HasName
  fun name(): String
interface P73GetName
  fun get(): P73HasName val
primitive _P73H
  fun name(): String => "lib._H"
type P73PubH is _P73H
primitive P73MakeH
  fun apply(): P73PubH => _P73H
class val P73Box[B: P73HasName val]
  let _b: B
  new val create(b: B) => _b = b
  fun get(): B => _b
trait P73Foo[A: P73GetName val]
  fun f(a: A): String => a.get().name()
trait P73Mid[X: P73HasName val] is P73Foo[P73Box[X]]
trait P73MidH is P73Mid[_P73H]

interface P74HasName
  fun name(): String
primitive _P74H
  fun name(): String => "lib._H"
type P74PubH is _P74H
primitive P74MakeH
  fun apply(): P74PubH => _P74H
class val P74Box[A: P74HasName val]
  let a: A
  new val create(a': A) => a = a'
  fun show(): String => a.name()
trait P74Foo[A: P74HasName val]
  fun f(x: A): String => x.name()

interface P75HasName
  fun name(): String
primitive _P75H
  fun name(): String => "lib._H"
type P75PubH is _P75H
primitive P75MakeH
  fun apply(): P75PubH => _P75H
class val P75Box[A: P75HasName val]
  let a: A
  new val create(a': A) => a = a'
  fun show(): String => a.name()
trait P75Foo[A: P75HasName val]
  fun f(x: A): String => x.name()

interface P76HasName
  fun name(): String
primitive _P76H
  fun name(): String => "lib._H"
type P76PubH is _P76H
primitive P76MakeH
  fun apply(): P76PubH => _P76H
trait P76Foo[A: P76HasName val]
  fun show(x: A): String => x.name()
  fun mk(): P76Foo[A] val => object val is P76Foo[A] end

interface P77HasName
  fun name(): String
primitive _P77H
  fun name(): String => "lib._H"
type P77PubH is _P77H
primitive P77MakeH
  fun apply(): P77PubH => _P77H
trait P77Show
  fun show(): String
trait P77Foo[A: P77HasName val]
  fun g(): P77Foo2[A] val => object val is P77Foo2[A] end
trait P77Foo2[A: P77HasName val]
  fun h(x: A): P77Show val => object val is P77Show fun show(): String => x.name() end

interface P78HasName
  fun name(): String
primitive _P78H
  fun name(): String => "lib._H"
type P78PubH is _P78H
primitive P78MakeH
  fun apply(): P78PubH => _P78H
interface P78Show
  fun show(): String
trait P78Foo[A: P78HasName val]
  fun k(): P78Foo[A] val => object val is P78Foo[A] end
  fun g(x: A): P78Show val => object val is P78Show fun show(): String => x.name() end

interface P79HasName
  fun name(): String
primitive _P79H
  fun name(): String => "lib._H"
primitive _P79H2
  fun name(): String => "lib._H2"
type P79PubH is (_P79H | _P79H2)
primitive P79MakeH
  fun apply(): P79PubH => _P79H
class val P79Wrap[A: P79HasName val] is P79HasName
  let a: A
  new val create(a': A) => a = a'
  fun name(): String => "w(" + a.name() + ")"
trait P79Foo[A: P79HasName val]
  fun show(): String => "foo"
  fun g(x: A): P79Foo[P79Wrap[A]] val => object val is P79Foo[P79Wrap[A]] fun show(): String => x.name() end

interface P80HasName
  fun name(): String
primitive _P80H
  fun name(): String => "lib._H"
primitive _P80H2
  fun name(): String => "lib._H2"
type P80PubH is (_P80H | _P80H2)
primitive P80MakeH
  fun apply(): P80PubH => _P80H
class val P80Wrap[A: P80HasName val] is P80HasName
  let a: A
  new val create(a': A) => a = a'
  fun name(): String => "w(" + a.name() + ")"
trait P80Foo[A: P80HasName val]
  fun show(): String => "foo"
  fun g(x: A): P80Foo[P80Wrap[A]] val => object val is P80Foo[P80Wrap[A]] fun show(): String => x.name() end

class val _P81K
  let n: U8 = 5
  new val create() => None

type P81PubK is _P81K

primitive P81MakeK
  fun apply(): P81PubK => _P81K

interface P82HasName
  fun name(): String
primitive P82H
  fun name(): String => "lib.H"
class val P82Wrap[A: P82HasName val] is P82HasName
  let a: A
  new val create(a': A) => a = a'
  fun name(): String => "w(" + a.name() + ")"
trait P82Foo[A: P82HasName val]
  fun show(): String => "foo"
  fun g(x: A): P82Foo[P82Wrap[A]] val =>
    object val is P82Foo[P82Wrap[A]]
      fun show(): String =>
        let xx: A = x
        let f = {(): String => xx.name()} val
        f()
    end

trait P83Foo
  fun go(): U8 =>
    let o = object
      fun _helper(): U8 => 7
      fun apply(): U8 => _helper()
    end
    o() + o._helper()
