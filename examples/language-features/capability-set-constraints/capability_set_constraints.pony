"""
Type parameters whose constraints have a capability set without a type.

* `Mailbox[A: #send]` takes a value that you can send to another actor. The
  constraint says nothing about the type, so `A` has no methods, and it isn't a
  subtype of `Any`.
* `Label[A: (Stringable #read & #share)]` combines a type with a set. The type
  gives `A` its methods. `val` is the only capability in both sets, so `A` is
  always a `val`.
* `Secret` is a `\nosupertype\` class, so it isn't a subtype of `Any`.
  `Any #send` rejects it, and `#send` accepts it.
"""
class \nosupertype\ Secret
  """
  A class that isn't a subtype of `Any`.
  """
  let _code: U32

  new iso create(code: U32) => _code = code

  fun matches(code: U32): Bool => _code == code

actor Mailbox[A: #send]
  """
  Holds the last value that `put` got. The first `take` after that gets the
  value, and later ones get `None`.
  """
  var _last: (A | None) = None

  be put(value: A) => _last = consume value

  be take(reader: {((A | None))} val) => reader(_last = None)

primitive Label[A: (Stringable #read & #share)]
  """
  Returns the name and the text of a `val`.
  """
  fun apply(name: String, value: A): String => name + ": " + value.string()
