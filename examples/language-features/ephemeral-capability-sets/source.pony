interface Source[A: Any #any*]
  """
  Returns values one at a time.
  """
  fun has_next(): Bool
  fun ref next(): A ?

type Moved[A: Any #any*] is A^
  """
  The type of a consumed `A`.
  """

class Stack[A: Any #any*]
  """
  The last value in is the first one out.
  """
  let _items: Array[A!] = Array[A!]

  fun ref push(item: A!) => _items.push(consume item)

  fun ref pop(): Moved[A!] ? => _items.pop()?

  fun size(): USize => _items.size()

primitive Collect
  """
  Puts what a source makes on a stack.
  """
  fun apply[A: Any #any*](source: Source[A]): Stack[A] =>
    """
    Take every value from the source.
    """
    let stack: Stack[A] ref = Stack[A]
    try
      while source.has_next() do
        let item: A! = source.next()?
        stack.push(consume item)
      end
    end
    stack
