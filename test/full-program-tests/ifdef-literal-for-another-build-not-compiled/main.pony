// No library has missing(), so the program links only if the literals in the
// branches for "never" aren't compiled.
use @missing[I32]()
use @pony_exitcode[None](code: I32)

trait val T
  fun f(): I32

class val HasF is T
  fun f(): I32 => 9

// Only the literals for "never" use this.
primitive Unused
  fun apply(): I32 => 1
  fun arg(y: I32 = @missing()): I32 => y

class Foo
  var n: I32 = 6

primitive P
  fun pick(): (T | None) =>
    ifdef "never" then object is T fun f(): I32 => @missing() end else None end

  fun generic[A: Any val](a: A): A =>
    let l = ifdef "never" then {(): A => @missing(); a} else {(): A => a} end
    l()

  // The calls copy the default argument.
  fun default(
    x: T =
      ifdef "never" then
        object is T
          fun f(): I32 =>
            let inner = {(): I32 => @missing()}
            inner() + @missing()
        end
      else
        object is T fun f(): I32 => 3 end
      end)
    : I32
  =>
    x.f()

  // The type of x is the literal's, without a union.
  fun or_return(): I32 =>
    let x =
      ifdef "never" then {(): I32 => @missing() + Unused()} else return 2 end
    x()

  fun or_error(): I32 ? =>
    let x =
      ifdef "never" then
        object
          fun _init() => Unused()
          fun f(): I32 => @missing() + Unused()
        end
      else
        error
      end
    x.f()

  fun bare_or_return(): I32 =>
    let x =
      ifdef "never" then @{(): I32 => @missing() + Unused()} else return 2 end
    x()

  fun behaviour_or_return(): I32 =>
    let x =
      ifdef "never" then object be go() => Unused() end else return 2 end
    x.go()
    1

  fun constructor_or_return(): I32 =>
    let x =
      ifdef "never" then
        object
          let n: I32 = Unused()
          be go() => None
        end
      else
        return 2
      end
    x.create()
    1

  // The literal is a type argument of the array, and has a method of T, which
  // the program calls.
  fun arrays(t: T): I32 =>
    let array =
      ifdef "never" then
        [object val is T fun f(): I32 => @missing() + Unused() end]
      else
        [object val is T fun f(): I32 => 4 end]
      end
    array.size().i32() + t.f()

// The behaviour's message has a tuple in it whose type is a union. One of its
// members has a literal for "never" and an interface that nothing else uses.
interface val HasG
  fun g(): USize

class val G is HasG
  fun g(): USize => 1

// The type of x is a union of two literals, and a call on it can omit the
// argument because both have a default argument. No value of the first literal
// exists, so its default argument isn't compiled.
primitive Defaults
  fun apply(): I32 =>
    let x =
      ifdef "never" then
        object fun f(g: I32 = @missing()): I32 => @missing() + g end
      else
        object fun f(g: I32 = 20): I32 => g + 1 end
      end
    x.f()

  // The lambda of the partial application omits the argument too, and only the
  // second literal's default argument is compiled.
  fun partially(): I32 =>
    let x =
      ifdef "never" then
        object
          fun f(
            g: {(): I32} val =
              ifdef not "never" then
                {(): I32 => let inner = {(): I32 => 10}; inner()}
              else
                {(): I32 => @missing()}
              end)
            : I32
          =>
            @missing() + g()
        end
      else
        object
          fun f(g: {(): I32} val = {(): I32 => 20}): I32 => g() + 1
        end
      end
    x~f()()

  // The lambda is a literal for "never" too. The calls that omit its argument
  // are on the lambda itself, on a type parameter and through an interface.
  fun lambda(): I32 =>
    let l = ifdef "never" then Unused~arg() else return 2 end
    l()

  fun lambda_on_type_parameter(): I32 =>
    let l = ifdef "never" then Unused~arg() else return 2 end
    _call_lambda(l)

  fun lambda_through_interface(): I32 =>
    let l = ifdef "never" then Unused~arg() else return 2 end
    _call_any_lambda(l)

  fun _call_lambda[A: LambdaDefault #read](a: A): I32 => a()

  fun _call_any_lambda(a: LambdaDefault box): I32 => a()

  // In this function and the next one, x never has a value in this build. So
  // the default argument of its literal isn't compiled. The call is on a type
  // parameter here, and through an interface in the next one.
  fun on_type_parameter(): I32 =>
    let x =
      ifdef "never" then
        object fun f(y: I32 = @missing()): I32 => y end
      else
        return 2
      end
    _call(x)

  fun through_interface(): I32 =>
    let x =
      ifdef "never" then
        object fun f(y: I32 = @missing()): I32 => y end
      else
        return 2
      end
    _call_any(x)

  fun _call[A: HasDefault #read](a: A): I32 => a.f()

  fun _call_any(a: HasDefault box): I32 => a.f()

interface HasDefault
  fun f(y: I32 = 1): I32

interface LambdaDefault
  fun apply(y: I32 = 1): I32

actor Traced
  be apply(size: USize) =>
    let x =
      ifdef "never" then
        let has_g: HasG = G
        ({(): USize => size} val, has_g)
      else
        ({(): USize => size + 1} val, None)
      end
    let after =
      object tag
        be go() =>
          match x
          | (let f: {(): USize} val, _) =>
            @pony_exitcode(if f() == (size + 1) then 100 else 8 end)
          end
      end
    after.go()

actor Main
  new create(env: Env) =>
    let foo: Foo ref = Foo
    let lambda =
      ifdef "never" then {(): I32 => @missing()} else {(): I32 => 5} end

    let tuple =
      ifdef "never" then
        (object fun f(): I32 => @missing() end, U8(1))
      else
        (object
          let foo': Foo = foo
          fun f(): I32 => foo'.n
        end, U8(2))
      end

    let second: U8 = match tuple | (_, let n: U8) => n end

    // The literal for "never" has another one in it.
    let nested =
      ifdef "never" then
        {(): I32 => let inner = {(): I32 => @missing()}; inner()}
      else
        {(): I32 => 7}
      end

    let actor_literal =
      ifdef "never" then
        object be go() => @missing() end
      else
        object be go() => None end
      end
    actor_literal.go()

    let picked: I32 = match P.pick() | let t: T => t.f() | None => 1 end

    if lambda() != 5 then
      @pony_exitcode(1)
    elseif second != 2 then
      @pony_exitcode(2)
    elseif nested() != 7 then
      @pony_exitcode(3)
    elseif picked != 1 then
      @pony_exitcode(4)
    elseif P.generic[U8](8) != 8 then
      @pony_exitcode(5)
    elseif (P.or_return() != 2) or (P.bare_or_return() != 2) or
      (P.behaviour_or_return() != 2) or (P.constructor_or_return() != 2) or
      ((try P.or_error()? else 2 end) != 2)
    then
      @pony_exitcode(6)
    elseif (P.default() != 3) or (P.default(HasF) != 9) then
      @pony_exitcode(10)
    elseif (Defaults() != 21) or (Defaults.partially() != 21) then
      @pony_exitcode(11)
    elseif (Defaults.on_type_parameter() != 2) or
      (Defaults.through_interface() != 2)
    then
      @pony_exitcode(12)
    elseif (Defaults.lambda() != 2) or
      (Defaults.lambda_on_type_parameter() != 2) or
      (Defaults.lambda_through_interface() != 2)
    then
      @pony_exitcode(13)
    elseif P.arrays(HasF) != 10 then
      @pony_exitcode(7)
    else
      // This sets the exit code to 100.
      Traced(env.args.size())
    end
