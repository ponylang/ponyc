struct Pointer[A]
  """
  A raw memory pointer to values of type A (or an opaque pointer when A is
  None). Because struct values carry no per-value runtime type information,
  Pointer[A] cannot be a member of a union or intersection type, or a subtype
  of any trait or interface. Most functions on a Pointer[A] are private to
  maintain memory safety.

  The garbage collector traces every Pointer that an actor can reach. That keeps
  the Pony heap allocation that it points into alive, but not the objects that
  the allocation references. To keep the elements of an Array alive, hold a
  readable reference to the Array, not only its `cpointer()`. A Pointer into an
  actor itself, such as at one of its fields, doesn't keep the actor alive. Hold
  a reference to the actor for that.

  The garbage collector also traces a Pointer that you never use. Tracing it can
  corrupt memory in these cases:

  * Its memory has been freed, or was a local variable of a function that has
    returned.
  * It points outside its allocation. That includes the address just past the
    end.
  * It points into another actor's heap, and this actor got it neither in a
    message nor from a readable object that it received in a message. For
    example, C code stored the Pointer and gave it to this actor.

  If C code frees the memory, replace every copy of the Pointer before or when
  that happens, for example with a null pointer.
  """
  // A can be a struct or a bare type, which have no type descriptor. So don't
  // match on a value of type A or put one in a union: ponyc accepts that here,
  // and the program can crash. See typeparam_takes in reify.c.
  new create() =>
    """
    A null pointer.
    """
    compile_intrinsic

  new _alloc(len: USize) =>
    """
    Space for len instances of A.
    """
    compile_intrinsic

  fun ref _realloc(len: USize, copy: USize): Pointer[A] =>
    """
    Keep the contents, but reserve space for len instances of A.
    """
    compile_intrinsic

  fun tag _unsafe(): Pointer[A] ref =>
    """
    Unsafe change in reference capability.
    """
    compile_intrinsic

  fun _convert[B](): this->Pointer[B] =>
    """
    Convert from Pointer[A] to Pointer[B].
    """
    compile_intrinsic

  fun _apply(i: USize): this->A =>
    """
    Retrieve index i.
    """
    compile_intrinsic

  fun _apply_unaligned(i: USize): this->A =>
    """
    Retrieve index i without assuming the pointer is aligned for type A.
    """
    compile_intrinsic

  fun ref _update(i: USize, value: A!): A^ =>
    """
    Set index i and return the previous value.
    """
    compile_intrinsic

  fun ref _update_unaligned(i: USize, value: A!): A^ =>
    """
    Set index i and return the previous value
    without assuming the pointer is aligned for type A.
    """
    compile_intrinsic

  fun _offset(n: USize): this->Pointer[A] =>
    """
    Return a pointer to the n-th element.
    """
    compile_intrinsic

  fun tag _tag_offset(n: USize): Pointer[A] tag =>
    """
    Return a tag pointer to the n-th element. It doesn't check `n`, so the
    pointer can point past the allocation. A pointer past the allocation must
    never leave builtin.
    """
     _unsafe()._offset(n)

  fun tag _element_size(): USize =>
    """
    Return the size of a single element in an array of type A.
    """
    compile_intrinsic

  fun tag _min_alloc(): USize =>
    """
    Return how many elements fill the runtime allocator's minimum block
    (`HEAP_MIN / element_size`), but always at least one. A smaller allocation is
    rounded up to the same block by the allocator anyway, so String and Array
    use this as a capacity floor (in their constructors, reserve, and compact)
    to avoid recording less space than the block actually provides (which would
    force pointless reallocations as the collection grows).
    """
    compile_intrinsic

  fun ref _insert(n: USize, len: USize): Pointer[A] =>
    """
    Creates space for n new elements at the head, moving following elements.
    The array length before this should be len, and the available space should
    be at least n + len.
    """
    compile_intrinsic

  fun ref _delete(n: USize, len: USize): A^ =>
    """
    Delete n elements from the head of pointer, compact remaining elements of
    the underlying array. The array length before this should be n + len.
    Returns the first deleted element.
    """
    compile_intrinsic

  fun _copy_to(that: Pointer[this->A!], n: USize): this->Pointer[A] =>
    """
    Copy n elements from this to that. The two can overlap.
    """
    compile_intrinsic

  fun tag usize(): USize =>
    """
    Convert the pointer into an integer. After this call, the actor collects
    garbage only between behaviors, for the rest of its life. `digestof` gives
    the same integer without that effect. Neither integer keeps the memory
    alive, so use one only while something else does.
    """
    compile_intrinsic

  fun tag is_null(): Bool =>
    """
    Return true for a null pointer, false for anything else.
    """
    compile_intrinsic

  fun tag eq(that: Pointer[A] tag): Bool =>
    """
    Return true if this address is that address.
    """
    compile_intrinsic

  fun tag lt(that: Pointer[A] tag): Bool =>
    """
    Return true if this address is less than that address.
    """
    compile_intrinsic

  fun tag ne(that: Pointer[A] tag): Bool => not eq(that)
  fun tag le(that: Pointer[A] tag): Bool => lt(that) or eq(that)
  fun tag ge(that: Pointer[A] tag): Bool => not lt(that)
  fun tag gt(that: Pointer[A] tag): Bool => not le(that)

  fun tag hash(): USize =>
    """
    Returns a hash of the address.
    """
    (digestof this).hash()

  fun tag hash64(): U64 =>
    """
    Returns a 64-bit hash of the address.
    """
    (digestof this).hash64()
