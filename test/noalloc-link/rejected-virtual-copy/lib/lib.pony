use "../keep"

interface val Put
  fun put(n: U64): U64

primitive Zero
  fun put(n: U64): U64 => 0

primitive One
  fun few(): U64 => 1
  fun put(n: U64): U64 => 1

primitive Two
  fun put(n: U64): U64 => 2

primitive Three
  fun put(n: U64): U64 => 3

primitive Four
  fun put(n: U64): U64 => 4

primitive Stores
  fun few(): U64 => 2
  fun \noinline\ put(n: U64): U64 =>
    let o = Object(n)
    Keep.store(Kept, o, false)
    o.n

primitive Forward
  fun apply(p: Put, n: U64): U64 => p.put(n)

interface val Few
  fun put(n: U64): U64
  fun few(): U64

primitive ForwardFew
  fun apply(p: Few, n: U64): U64 => p.put(n)
