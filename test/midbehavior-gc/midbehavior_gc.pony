"""
Checks that collection during a behavior reuses dead storage while keeping what
the behavior can still reach.

In frames and recursion: arrays held by suspended callers, including callers in
a recursion with no loop, as it descends and as it unwinds; an array held only
as the value a recursive call returns; and an array held across a recursive
call that can use a native frame map.

In deep recursion, in an optimized build: that a recursion whose ordinary calls
can become loops or jumps doesn't overflow the stack, and that the actor
collects during it. Each level allocates. After its recursive call, it does
nothing, returns a value that it already has, or does something that the
optimizer can do in a loop. Also that an object that only such a recursion
refers to stays alive, a buffer that only a returned `Pointer[U8]` refers to,
and an array that only a `then` clause reads after a call or a loop in a
`return` expression.

In loops, where an optimized build keeps the referring object on the stack: an
array that only a loop's iterator refers to; and an array that only an object
refers to, when the loop replaces the array in that object's field, when only a
second object refers to that object, or when that object is embedded in another
one.

In loops in which nothing can allocate, entered when a collection is due:
objects that the loop reaches only through a variable it updates. The loop runs
on its own, inside a loop that doesn't allocate, or inside a loop that
allocates. A loop that reaches no object is checked as well. In an optimized
build, such a loop can have a copy without its poll, which runs when no
collection is due on entry to the loop. Only a ponyc from the release preset
makes that copy: the runtime of the debug preset checks its asserts before the
heap test of the poll.

In a loop that allocates, entered when no collection is due: that the loop's
poll collects once the actor's heap grows past its next collection threshold.

For a `struct` with a field that refers to an object: that an actor still
collects during a behavior after it stores an object in that field. The
`struct` is in the actor's own heap, or is an `embed` field of a class in that
heap, or is an `embed` field of the actor, or is inside an `embed` class or an
`embed` struct of the actor, or is in `Main`'s heap and held as an `iso` or as
a `val`. In each of these cases, the collection also keeps the stored object.
The `struct` can also be used only inside a method that has returned. That
method stores straight into a new `struct`, or into one of two, or into one
that a loop replaces, or it passes the `struct` to the method that stores. When
the `struct` is in a foreign function's memory, the store stops collection
during behaviors. A store into a `struct` in a foreign function's memory also
does so after a store into a `struct` in the actor's heap. An actor that holds
a `struct` in a foreign function's memory without storing into it still
collects.

For an array: that an actor still collects during a behavior after it clones
an empty array of objects.

For a call in the middle of a larger expression or statement: that the actor
collects during the call, and that what the rest of the expression and the
behavior still use stays as it is.

For a default argument that the receiver's class has, the `eq` of a value
pattern, and the expression of such a pattern: that the actor collects while
that code runs, and that what the calls and the behavior still use stays as it
is.

For an object that the actor sends away: that no collection reads the object
after that, whether a consumed field or a tuple still refers to it, and that
the actor collects while it still owns the object.

For `fun tag` methods: that an actor collects during a loop or recursion in a
`fun tag` called through a `ref`, `val`, or `box` receiver on a class, actor
`this`, primitive, or interface while keeping caller roots alive.

Also checks objects with finalizers, objects sent to or received from other
actors, and the children of a shared `val` that a message also carries as a
`tag`. It also checks that an actor can still collect after it gives up its last
reference to an object with a finalizer. What that object refers to stays alive
while something else uses it or while the finalizer needs it. The object itself
stays alive while something uses an object embedded in it.

It also checks that an actor collects during a loop that calls the runtime only
to allocate, once the actor's heap passes the collection threshold. Last, it
checks that two methods run without crashing and return the right values: a
recursive actor method returning `(USize | None)`, called on `this` from a
behavior, and a class method whose collecting copy never polls.
"""
