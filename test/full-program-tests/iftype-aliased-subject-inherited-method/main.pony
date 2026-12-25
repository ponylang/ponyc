use @pony_exitcode[None](code: I32)

// A type runs the same specialization of a generic method whether it declares
// the specializations or inherits them. A C iso meets `A! <: C tag`, and a
// C trn meets `A! <: C box`.

class C

trait Tr
  fun tagged[A: C #any, B: A](): String => "default"
  fun tagged[A: C #any, B: A](): String iftype A! <: C tag and B <: C iso =>
    "iso"

  fun boxed[A: C #any, B: A](): String => "default"
  fun boxed[A: C #any, B: A](): String iftype A! <: C box and B <: C trn =>
    "trn"

primitive Inherits is Tr

primitive Declares
  fun tagged[A: C #any, B: A](): String => "default"
  fun tagged[A: C #any, B: A](): String iftype A! <: C tag and B <: C iso =>
    "iso"

  fun boxed[A: C #any, B: A](): String => "default"
  fun boxed[A: C #any, B: A](): String iftype A! <: C box and B <: C trn =>
    "trn"

actor Main
  new create(env: Env) =>
    let results = [
      (Inherits.tagged[C iso, C iso](), "iso")
      (Declares.tagged[C iso, C iso](), "iso")
      (Inherits.boxed[C trn, C trn](), "trn")
      (Declares.boxed[C trn, C trn](), "trn")
      (Inherits.tagged[C ref, C ref](), "default")
      (Declares.tagged[C ref, C ref](), "default")
      (Inherits.boxed[C iso, C iso](), "default")
      (Declares.boxed[C iso, C iso](), "default")
    ]

    var ok = true

    for (i, (result, expected)) in results.pairs() do
      if result != expected then
        env.err.print(i.string() + ": " + result + ", expected " + expected)
        ok = false
      end
    end

    if ok then @pony_exitcode(1) end
