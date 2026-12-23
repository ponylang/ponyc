// The types here nest one generic type deeply, or name aliases that are
// recursive through each other.

class N0
class N1
class N2
class N3
class N4
class N5
class N6
class N7
type E0 is (N0 | N1 | Array[E0] | Array[E1])
type E1 is (N2 | N3 | Array[E1] | Array[E2])
type E2 is (N4 | N5 | Array[E2] | Array[E3])
type E3 is (N6 | N7 | Array[E3] | Array[E0])

type Deep is Array[Array[Array[Array[Array[Array[U8]]]]]]
type OtherDeep is Array[Array[Array[Array[Array[Array[U16]]]]]]
type Recursive is Array[Array[Array[E0]]]
type Union is Array[Array[Array[Array[Array[(N0 | N1)]]]]]
type Swapped is Array[Array[Array[Array[Array[(N1 | N0)]]]]]

trait Named[T]
  fun name(): String

class Box[T] is Named[T]
  let _name: String

  new create(name': String) =>
    _name = name'

  fun name(): String => _name

class Holder[T]
  var _box: Box[T]

  new create(box': Box[T]) =>
    _box = box'

  fun ref swap(box': Box[T]): Box[T] => _box = box'

actor Main
  new create(env: Env) =>
    let deep: Deep = Array[Array[Array[Array[Array[Array[U8]]]]]]
    deep.push(Array[Array[Array[Array[Array[U8]]]]])
    env.out.print(deep.size().string())

    env.out.print(swap_name[Deep]("deep"))
    env.out.print(swap_name[Recursive]("recursive"))
    env.out.print(trait_name(Box[Deep]("deep trait")))
    env.out.print(recursive_trait_name(Box[Recursive]("recursive trait")))

    env.out.print(which(Box[Deep]("")))
    env.out.print(which(Box[OtherDeep]("")))
    env.out.print(which(Box[Recursive]("")))
    env.out.print(which(Box[Swapped]("")))
    env.out.print(which(Box[U8]("")))

  fun swap_name[T](name: String): String =>
    Holder[T](Box[T](name)).swap(Box[T]("new")).name()

  fun trait_name(named: Named[Deep]): String => named.name()

  fun recursive_trait_name(named: Named[Recursive]): String => named.name()

  fun which(x: Any ref): String =>
    match x
    | let _: Box[Recursive] => "is recursive"
    | let _: Box[Deep] => "is deep"
    | let _: Box[OtherDeep] => "is other deep"
    | let _: Box[Union] => "is union"
    else
      "is something else"
    end
