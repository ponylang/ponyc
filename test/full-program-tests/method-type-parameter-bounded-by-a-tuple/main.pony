// A type argument can put a tuple or a viewpoint in the bound of a method's
// type parameter. The program can't write one there.

interface val Pick[Q: Any val]
  fun pick[Z: Q](z: Z): Any val

interface val PickSame[Q: Any val]
  fun pick[Z: Q](z: Z): Q

class val Give[A: Any val]
  new val create() => None
  fun pick[Z: A](z: Z): Z => z

interface PickView[Q: Any #read]
  fun pick[Z: Q](z: Z): Any tag

class GiveView[A: Any #read]
  new create() => None
  fun pick[Z: A](z: Z): Z => z

// The capability of Z has to follow from the type argument. With a wider one,
// this->Z and Z! aren't a Z.
class val GiveThroughThis[A: Any val]
  new val create() => None
  fun pick[Z: A](z: Z): this->Z => z

class val GiveAlias[A: Any val]
  new val create() => None
  fun pick[Z: A](z: Z): Z! => z

interface val PickTag[Q: Any tag]
  fun pick[Z: Q](z: Z): Q

class val GiveTag[A: Any tag]
  new val create() => None
  fun pick[Z: A](z: Z): this->Z => z

interface val PickShare[Q: Any #share]
  fun pick[Z: Q](z: Z): Q

class val GiveShare[A: Any #share]
  new val create() => None
  fun pick[Z: A](z: Z): this->Z => z

interface PickAny[Q: Any #any]
  fun pick[Z: Q](z: Z): (Data iso^, U8)

class GiveBack[A: Any #any]
  new create() => None
  fun pick[Z: A](z: Z): Z^ => consume z

interface PickReadable[Q: Any #read]
  fun pick[Z: Q](z: Z): Q

class GiveReadableAlias[A: Any #read]
  new create() => None
  fun pick[Z: A](z: Z): Z! => z

class GiveReadableBack[A: Any #read]
  new create() => None
  fun pick[Z: A](z: Z): Z^ => consume z

class val Other

class Data

class Holds[T: Data #read]
  let _t: T
  new create(t: T) => _t = t

  fun of_type_parameter(): Bool =>
    let p: PickView[this->T] = GiveView[this->T]
    p.pick[this->T](_t) is _t

  fun alias(): Bool =>
    let p: PickReadable[this->T] = GiveReadableAlias[this->T]
    p.pick[this->T](_t) is _t

  fun back(): Bool =>
    let p: PickReadable[this->T] = GiveReadableBack[this->T]
    p.pick[this->T](_t) is _t

  fun of_class(d: this->Data): Bool =>
    let p: PickView[this->Data] = GiveView[this->Data]
    p.pick[this->Data](d) is d

primitive Show[A: Any val]
  fun apply(a: A): String =>
    let p: Pick[A] = Give[A]
    match p.pick[A](a)
    | (let s: String, let n: U8) => s + n.string()
    | let s: String => s
    else
      "else"
    end

  fun same(a: A): A =>
    let p: PickSame[A] = Give[A]
    p.pick[A](a)

  fun through_this(a: A): A =>
    let p: PickSame[A] = GiveThroughThis[A]
    p.pick[A](a)

  fun alias(a: A): A =>
    let p: PickSame[A] = GiveAlias[A]
    p.pick[A](a)

  fun in_a_match(g: (GiveThroughThis[A] | Other)): String =>
    match \exhaustive\ g
    | let p: PickSame[A] => "give"
    | let o: Other => "other"
    end

class View[A: Any #read]
  new create() => None
  fun apply(a: val->A): val->A =>
    let p: PickSame[val->A] = GiveThroughThis[val->A]
    p.pick[val->A](a)

actor Main
  new create(env: Env) =>
    env.out.print(Show[String]("string"))
    env.out.print(Show[(String, U8)](("tuple", 1)))
    env.out.print(Show[(String | (String, U8))](("union", 2)))
    env.out.print(Show[(String, U8)].same(("same", 3))._1)

    let p: Pick[(String, U8)] = Give[(String, U8)]
    match p.pick[(String, U8)](("direct", 4))
    | (let s: String, let n: U8) => env.out.print(s + n.string())
    end

    env.out.print(Show[(String, U8)].through_this(("this", 5))._1)
    env.out.print(Show[(String, U8)].alias(("alias", 6))._1)
    match Show[(String | (String, U8))].through_this("union")
    | let s: String => env.out.print(s)
    end
    env.out.print(Show[(String, U8)].in_a_match(GiveThroughThis[(String, U8)]))
    env.out.print(View[String]("view"))

    let same: PickSame[(U8, U8)] = GiveAlias[(U8, U8)]
    env.out.print(same.pick[(U8, U8)]((7, 8))._2.string())
    let same': PickSame[(U8, U8)] = GiveThroughThis[(U8, U8)]
    env.out.print(same'.pick[(U8, U8)]((8, 9))._2.string())

    let h = Holds[Data](Data)
    env.out.print(h.of_type_parameter().string())
    env.out.print(h.of_class(Data).string())
    env.out.print(h.alias().string())
    env.out.print(h.back().string())

    let d: Data tag = Data
    let tags: PickTag[(Data tag, Data tag)] = GiveTag[(Data tag, Data tag)]
    env.out.print((tags.pick[(Data tag, Data tag)]((d, d))._2 is d).string())
    let share: PickShare[(Data tag, String)] = GiveShare[(Data tag, String)]
    env.out.print(share.pick[(Data tag, String)]((d, "share"))._2)
    let any: PickAny[(Data iso, U8)] = GiveBack[(Data iso, U8)]
    env.out.print(any.pick[(Data iso, U8)]((recover Data end, 10))._2.string())
