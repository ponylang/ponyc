"""
Type parameters whose constraints have a capability set without a type, and an
`iftype` condition that has one.

* `Mailbox[A: #send]` takes a value that you can send to another actor. The
  constraint says nothing about the type, so `A` has no methods, and it isn't a
  subtype of `Any`.
* `Label[A: (Stringable #read & #share)]` combines a type with a set. The type
  gives `A` its methods. `val` is the only capability in both sets, so `A` is
  always a `val`.
* `Secret` is a `\nosupertype\` class, so it isn't a subtype of `Any`.
  `Any #send` rejects it, and `#send` accepts it.
* `Broadcast` sends a value to two mailboxes. The condition
  `iftype A <: #share` is true when `A` is a `val` or a `tag`, whatever its type
  is. Only one actor can have an `iso`, so that goes to the first mailbox.

Open this file with `pony-lsp` in an editor that supports the semantic token
types `modifier` and `method`. In `new iso create`, `pony-lsp` reports `iso` as
a modifier and `create` as a method. The editor theme determines their colors.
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

primitive Broadcast
  """
  Sends a `val` or a `tag` to both mailboxes, and an `iso` only to the first.
  """
  fun apply[A: #send](value: A, first: Mailbox[A], second: Mailbox[A]) =>
    iftype A <: #share then
      first.put(value)
      second.put(value)
    else
      first.put(consume value)
    end
