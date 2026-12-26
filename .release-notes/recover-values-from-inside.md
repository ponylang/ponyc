## Accept more uses of objects that a `recover` block makes

Inside a `recover` block, code can use the objects that it makes there without restrictions. The compiler lost track of that for an object that the code reached through a field, a tuple element, a `.>` chain or another expression. It treated those like objects from outside the block, and rejected code like this:

```pony
class Order
  let lines: Array[Line] = Array[Line]
  var count: USize = 0

  new ref create() => None

class Line
  new ref create() => None

primitive MakeOrder
  fun apply(): Order iso^ =>
    recover iso
      let order = Order
      order.lines.push(Line)     // can't call method on non-sendable object
      let pair = (order, U8(1))
      pair._1.count = 1          // can't assign to field of non-sendable object
      order
    end
```

It compiles now. You can also assign to a field of an `iso` object from outside the block.
