// With ThinLTO, each package is a module of its own. LTO imports a small method
// into the module that calls it, but not a big one or a \noinline\ one. The
// check still has to see what they do.
primitive Big
  fun apply(n: U64): U64 =>
    var x = n
    x = if (x % 3) == 0 then (x * 3) + 0 else x.rotl(1) xor 1 end
    x = if (x % 4) == 1 then (x * 5) + 1 else x.rotl(2) xor 8 end
    x = if (x % 5) == 2 then (x * 7) + 2 else x.rotl(3) xor 15 end
    x = if (x % 6) == 0 then (x * 9) + 3 else x.rotl(4) xor 22 end
    x = if (x % 7) == 1 then (x * 11) + 4 else x.rotl(5) xor 29 end
    x = if (x % 8) == 2 then (x * 13) + 5 else x.rotl(6) xor 36 end
    x = if (x % 9) == 0 then (x * 15) + 6 else x.rotl(7) xor 43 end
    x = if (x % 10) == 1 then (x * 17) + 7 else x.rotl(8) xor 50 end
    x = if (x % 11) == 2 then (x * 19) + 8 else x.rotl(9) xor 57 end
    x = if (x % 12) == 0 then (x * 21) + 9 else x.rotl(10) xor 64 end
    x = if (x % 13) == 1 then (x * 23) + 10 else x.rotl(11) xor 71 end
    x = if (x % 14) == 2 then (x * 25) + 11 else x.rotl(12) xor 78 end
    x = if (x % 15) == 0 then (x * 27) + 12 else x.rotl(13) xor 85 end
    x = if (x % 16) == 1 then (x * 29) + 13 else x.rotl(14) xor 92 end
    x = if (x % 17) == 2 then (x * 31) + 14 else x.rotl(15) xor 99 end
    x = if (x % 18) == 0 then (x * 33) + 15 else x.rotl(16) xor 106 end
    x = if (x % 19) == 1 then (x * 35) + 16 else x.rotl(17) xor 113 end
    x = if (x % 20) == 2 then (x * 37) + 17 else x.rotl(18) xor 120 end
    x = if (x % 21) == 0 then (x * 39) + 18 else x.rotl(19) xor 127 end
    x = if (x % 22) == 1 then (x * 41) + 19 else x.rotl(20) xor 134 end
    x = if (x % 23) == 2 then (x * 43) + 20 else x.rotl(21) xor 141 end
    x = if (x % 24) == 0 then (x * 45) + 21 else x.rotl(22) xor 148 end
    x = if (x % 25) == 1 then (x * 47) + 22 else x.rotl(23) xor 155 end
    x = if (x % 26) == 2 then (x * 49) + 23 else x.rotl(24) xor 162 end
    x = if (x % 27) == 0 then (x * 51) + 24 else x.rotl(25) xor 169 end
    NotInlined(x)

primitive NotInlined
  fun \noinline\ apply(n: U64): U64 =>
    n + 1

// Can be inlined into a \noalloc\ method of another package. Then that package
// has to see OnlyFromMarked too, which it doesn't call itself.
primitive Marked
  fun \noalloc\ apply(n: U64): U64 =>
    OnlyFromMarked(n)

primitive OnlyFromMarked
  fun \noinline\ apply(n: U64): U64 =>
    n * 2

// With this many implementers, a call through the trait goes through the
// vtable. LTO can still find out which method it runs, and inline that into a
// \noalloc\ method of another package. Then that package has to see Tripled
// too.
trait val Step
  fun \noalloc\ step(n: U64): U64

primitive Step1 is Step
  fun \noalloc\ step(n: U64): U64 => Tripled(n) + 1

primitive Step2 is Step
  fun \noalloc\ step(n: U64): U64 => Tripled(n) + 2

primitive Step3 is Step
  fun \noalloc\ step(n: U64): U64 => Tripled(n) + 3

primitive Step4 is Step
  fun \noalloc\ step(n: U64): U64 => Tripled(n) + 4

primitive Step5 is Step
  fun \noalloc\ step(n: U64): U64 => Tripled(n) + 5

primitive Tripled
  fun \noinline\ apply(n: U64): U64 =>
    n * 3
