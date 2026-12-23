use @pony_exitcode[None](code: I32)
use @pony_get_exitcode[I32]()

primitive Record
  fun apply(bit: I32) => @pony_exitcode(@pony_get_exitcode() or bit)

class R
class Wrap[A]

class D
  let _bit: I32
  new create(bit: I32) => _bit = bit
  fun dispose() => Record(_bit)

// The capability of the receiver decides these conditions. They hold for a ref
// receiver of T and for a box receiver of H.
trait T[A: Any #any]
  fun box with_block() ? =>
    with d = D(1) do
      iftype A <: Wrap[this->R] #any then error end
    end

  fun box then_clause() ? =>
    try
      error
    else
      iftype A <: Wrap[this->R] #any then error end
    then
      Record(2)
    end

class C is T[Wrap[R ref]]

primitive P
  fun with_block[A: Any #any](
    a: U8 =
      try
        with d = D(4) do
          iftype A <: Wrap[R box] #any then error else 0 end
        end
      else
        0
      end)
  =>
    None

  fun then_clause[A: Any #any](
    a: U8 =
      try
        try
          error
        else
          iftype A <: Wrap[R box] #any then error else 0 end
        then
          Record(8)
        end
      else
        0
      end)
  =>
    None

class H
  fun box apply() =>
    P.with_block[Wrap[this->R]]()
    P.then_clause[Wrap[this->R]]()

actor Main
  new create(env: Env) =>
    // Each cleanup sets one bit of the exit code.
    try C.with_block()? end
    try C.then_clause()? end
    let h: H box = H
    h()
