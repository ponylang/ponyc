interface box ReadSeq[A]
  """
  The readable interface of a sequence.
  """
  // A can be a struct or a bare type, which have no type descriptor. So don't
  // match on a value of type A or put one in a union: ponyc accepts that here,
  // and the program can crash. See typeparam_takes in reify.c.
  fun size(): USize
    """
    Returns the number of elements in the sequence.
    """

  fun apply(i: USize): this->A ?
    """
    Returns the i-th element of the sequence. Raises an error if the index
    is out of bounds. Note that this returns this->A, not A.
    """

  fun values(): Iterator[this->A]^
    """
    Returns an iterator over the elements of the sequence. Note that this
    iterates over this->A, not A.
    """

interface box ReadElement[A: #any*]
  """
  Used to show that a ReadSeq can return an element of a specific unmodified
  type.
  """
  // A can be a struct or a bare type, which have no type descriptor. So don't
  // match on a value of type A or put one in a union: ponyc accepts that here,
  // and the program can crash. See typeparam_takes in reify.c.
  fun apply(i: USize): A ?
