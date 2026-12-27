use @pony_exitcode[None](code: I32)
use @pony_get_exitcode[I32]()

// A Box[A!] is a Box[X tag] when A is an X iso. Each type below holds objects
// that were made as the other one. The collector has to keep what their fields
// hold. A finaliser that runs while Main holds the boxes sets the exit code
// to 2. Otherwise it's 1.
class X
class Other

class val Mark
  new val create() => None
  fun _final() => if @pony_get_exitcode() == 0 then @pony_exitcode(2) end

class Box[A]
  let mark: Mark = Mark

class Holder[A: Any #send]
  let _held: Array[(Box[A!] val | Other tag)] = _held.create()

  fun ref push(x: Box[A!] val) => _held.push(x)
  fun make(): Box[A!] val => recover val Box[A!] end
  fun size(): USize => _held.size()

actor Main
  let _held: Array[(Box[X tag] val | Other tag)] = _held.create()
  let _holder: Holder[X iso] = Holder[X iso]

  new create(env: Env) =>
    var i: USize = 0
    while i < 200 do
      _held.push(_holder.make())
      _holder.push(recover val Box[X tag] end)
      i = i + 1
    end
    churn(20)

  be churn(n: USize) =>
    let junk = Array[String]
    var i: USize = 0
    while i < 20000 do
      junk.push(recover String.>append("junk ").>append(i.string()) end)
      i = i + 1
    end
    if n > 0 then churn(n - 1) else check() end

  fun ref check() =>
    if (_held.size() == 200) and (_holder.size() == 200) and
      (@pony_get_exitcode() == 0)
    then
      @pony_exitcode(1)
    end
