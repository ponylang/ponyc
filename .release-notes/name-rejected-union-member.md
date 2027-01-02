## Fix error details that name the wrong member of a union

If the receiver of a call has a union type, one member that can't call its own method is enough to reject the call. The details of the error could blame a member that can call its method. Here they blame `Cat val`, but the problem is `Dog val`:

```pony
class Cat
  fun box rename() => None

class Dog
  fun ref rename() => None

primitive P
  fun f(pet: (Cat val | Dog val)) =>
    pet.rename()
```

```
receiver type is not a subtype of target type
  receiver type: (Cat val | Dog val)
  target type: (Cat ref^ | Dog ref^)
  Cat val is not a subtype of Cat ref^: val is not a subcap of ref^
  Cat val is not a subtype of Dog ref^
  Cat val is not a subtype of any element of (Cat ref^ | Dog ref^)
  not every element of (Cat val | Dog val) is a subtype of (Cat ref^ | Dog ref^)
```

Now the details point to the method of `Dog` and name that member:

```
receiver type is not a subtype of target type
  receiver type: (Cat val | Dog val)
  this method needs a ref receiver, but the receiver can be Dog val
  Dog val is not a subtype of Dog ref^: val is not a subcap of ref^
```

The same goes for an intersection, for a type parameter with a union or an intersection as its constraint, and for the value pattern of a `match`, which calls `eq`. The details are unchanged for an `addressof`, and if a member of an intersection accepts the call.
