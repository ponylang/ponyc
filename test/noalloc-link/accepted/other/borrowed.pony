// The object that a \noalloc\ method in main.pony passes to BorrowMarked only
// stays on the stack if LTO inlines the calls on the way to Borrow.run. Code
// that isn't checked calls the same methods.
class Borrowed
  var n: U64
  new create(n': U64) => n = n'

trait val Borrow
  fun run(b: Borrowed): U64

primitive Borrow1 is Borrow
  fun run(b: Borrowed): U64 => b.n + 1
primitive Borrow2 is Borrow
  fun run(b: Borrowed): U64 => b.n * 2
primitive Borrow3 is Borrow
  fun run(b: Borrowed): U64 => b.n - 3
primitive Borrow4 is Borrow
  fun run(b: Borrowed): U64 => b.n = 4; b.n
primitive Borrow5 is Borrow
  fun run(b: Borrowed): U64 => b.n / 5

primitive BorrowForward
  fun apply(o: Borrow, b: Borrowed): U64 => o.run(b)

primitive BorrowMarked
  fun \noalloc\ apply(o: Borrow, b: Borrowed): U64 => BorrowForward(o, b)

primitive BorrowHelper
  fun apply(o: Borrow, b: Borrowed): U64 => BorrowMarked(o, b)

// BorrowJob1.job passes a new object to a \noalloc\ method that makes a virtual
// call. Nothing that the call can run allocates, so LTO can inline it all.
trait val BorrowJob
  fun job(n: U64): U64

primitive BorrowJob1 is BorrowJob
  fun job(n: U64): U64 => BorrowMarked(Borrow1, Borrowed(n))
primitive BorrowJob2 is BorrowJob
  fun job(n: U64): U64 => n + 2
primitive BorrowJob3 is BorrowJob
  fun job(n: U64): U64 => n + 3
primitive BorrowJob4 is BorrowJob
  fun job(n: U64): U64 => n + 4
primitive BorrowJob5 is BorrowJob
  fun job(n: U64): U64 => n + 5

// The vtable of a number has a function that unboxes the number first. LTO
// finds out that BorrowHash runs the one for U32.hash. Text.hash allocates.
interface val BorrowHashed
  fun hash(): USize

class val Text is BorrowHashed
  let _text: String
  new val create(text: String) => _text = text
  fun hash(): USize => (_text + "!").hash()

primitive BorrowHash
  fun apply(h: BorrowHashed): USize => h.hash()
