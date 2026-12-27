// The constraint of B names A. Where a condition on A holds, a B is a Bag of
// that A, in an iftype and in a guarded method.
trait Animal
  fun sound(): String

class Dog is Animal
  fun sound(): String => "woof"

class Bag[X]
  let _x: X

  new create(x: X) =>
    _x = consume x

  fun box item(): this->X => _x

primitive Say
  fun one[X: Animal box](bag: Bag[X] ref): String => bag.item().sound()

  fun two[X: Animal box, Y: Bag[X] ref](bag: Y): String =>
    one[X](bag) + " " + one[X](bag)

trait Speaker[A: Any #any, B: Bag[A] ref]
  fun guarded(bag: B): String iftype A <: Animal box => Say.two[A, B](bag)
  fun guarded(bag: B): String => "guarded: none"

  fun branch(bag: B): String =>
    iftype A <: Animal box then Say.two[A, B](bag) else "branch: none" end

class Same[A: Any #any, B: Bag[A] ref] is Speaker[A, B]
class Swapped[B: Any #any, A: Bag[B] ref] is Speaker[B, A]
class Closed is Speaker[Animal box, Bag[Animal box] ref]
class Eight is Speaker[U8, Bag[U8] ref]

primitive InMethod
  fun apply[A: Any #any, B: Bag[A] ref](bag: B): String =>
    let after: B =
      iftype A <: Animal box then
        let inner: B = bag
        inner
      else
        bag
      end

    iftype A <: Animal box then
      let say = {(b: B): String => iftype A <: Animal box then
        Say.one[A](b) else "lambda: none" end}
      say(after)
    else
      "method: none"
    end

actor Main
  new create(env: Env) =>
    let dog = Bag[Animal box](Dog)
    let same: Same[Animal box, Bag[Animal box] ref] box =
      Same[Animal box, Bag[Animal box] ref]
    let swapped: Swapped[Animal box, Bag[Animal box] ref] box =
      Swapped[Animal box, Bag[Animal box] ref]

    env.out.print(same.guarded(dog))
    env.out.print(same.branch(dog))
    env.out.print(swapped.guarded(dog))
    env.out.print(swapped.branch(dog))
    env.out.print(Closed.guarded(dog))
    env.out.print(Closed.branch(dog))
    env.out.print(InMethod[Animal box, Bag[Animal box] ref](dog))

    let byte = Bag[U8](8)
    env.out.print(Eight.guarded(byte))
    env.out.print(Eight.branch(byte))
    env.out.print(InMethod[U8, Bag[U8] ref](byte))
