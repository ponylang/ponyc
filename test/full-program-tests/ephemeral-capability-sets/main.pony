use @pony_exitcode[None](code: I32)
use @pony_ctx[Pointer[None]]()
use @pony_triggergc[None](ctx: Pointer[None])

// Values go through generic code whose type parameters have #send* and #any*,
// with type arguments of each kind. Sink collects its garbage before it reads
// what it holds. The exit code has one bit for each check that passes.

trait Item
  fun number(): U64

class Tree is Item
  let _leaves: Array[Leaf] = Array[Leaf]

  new iso create(n: U64) =>
    _leaves.push(Leaf(n))
    _leaves.push(Leaf(n * 10))

  fun ref grow(n: U64) => _leaves.push(Leaf(n))

  fun number(): U64 =>
    var sum: U64 = 0
    for leaf in _leaves.values() do sum = sum + leaf.n end
    sum

class Leaf
  let n: U64
  new create(n': U64) => n = n'

class Draft is Item
  var _n: U64
  new trn create(n: U64) => _n = n
  fun ref add(n: U64) => _n = _n + n
  fun number(): U64 => _n

interface Producer[A: Item #any*]
  fun ref next(): (A | None)

class Trees is Producer[Tree iso^]
  var _left: U64 = 3
  fun ref next(): (Tree iso^ | None) =>
    if _left == 0 then None else Tree(_left = _left - 1) end

class Drafts is Producer[Draft trn^]
  var _left: U64 = 3
  fun ref next(): (Draft trn^ | None) =>
    if _left == 0 then None else Draft(_left = _left - 1) end

class Shared is Producer[Tree val]
  let _tree: Tree val = Tree(5)
  var _left: U64 = 2
  fun ref next(): (Tree val | None) =>
    if (_left = _left - 1) == 0 then None else _tree end

primitive Collect
  fun apply[A: Item #any*](from: Producer[A]): Array[A!] =>
    let all = Array[A!]
    while true do
      match from.next()
      | let item: A! => all.push(consume item)
      | None => break
      end
    end
    all

// `(A!)^` can't be written without an alias.
type Moved[A: Item #any*] is A^

// Holds a value in a field, and gives back the one that was there.
class Slot[A: Item #any*]
  var _item: A!
  new create(item: A!) => _item = consume item
  fun ref swap(item: A!): Moved[A!] => _item = consume item

actor Sink[A: Item #send*]
  let _done: {(A!)} val
  var _held: (A! | None) = None

  new create(done: {(A!)} val) => _done = done

  be put(item: A!) =>
    _held = consume item
    wait(20)

  be wait(turns: U32) =>
    Array[U64].init(0xDEAD, 512)
    @pony_triggergc(@pony_ctx())

    if turns > 0 then
      wait(turns - 1)
    else
      match _held = None
      | let item: A! => _done(consume item)
      end
    end

// Each branch is for some of the capabilities that A can have.
primitive Kind
  fun apply[A: Item #any*](): U8 =>
    iftype A <: Item val then 1
    elseif A <: Item #send* then 2
    elseif A <: Item #any* then 3
    else 4
    end

actor Main
  var _passed: I32 = 0

  new create(env: Env) =>
    let trees = Collect[Tree iso^](Trees)
    try
      let tree: Tree iso = trees.pop()?
      tree.grow(100)
      let frozen: Tree val = consume tree
      check(0, (trees.size() == 2) and (frozen.number() == 111))
    end

    let drafts = Collect[Draft trn^](Drafts)
    try
      let draft: Draft trn = drafts.pop()?
      draft.add(100)
      let frozen: Draft val = consume draft
      check(1, (drafts.size() == 2) and (frozen.number() == 101))
    end

    let shared = Collect[Tree val](Shared)
    check(2, shared.size() == 2)

    let slot = Slot[Tree iso^](Tree(1))
    let first: Tree iso = slot.swap(Tree(2))
    first.grow(1000)
    let second: Tree iso = slot.swap(Tree(3))
    check(3, (first.number() == 1011) and (second.number() == 22))

    check(4, (Kind[Tree val]() == 1) and (Kind[Tree iso^]() == 2) and
      (Kind[Draft trn^]() == 3))

    let me: Main tag = this
    Sink[Tree iso^]({(tree: Tree iso) => me.got_tree(consume tree)})
      .put(Tree(7))
    Sink[Tree val]({(tree: Tree val) => me.got_shared(tree)}).put(Tree(8))

  fun ref check(bit: U32, ok: Bool) =>
    if ok then
      _passed = _passed or (I32(1) << bit)
      @pony_exitcode(_passed)
    end

  be got_tree(tree: Tree iso) =>
    tree.grow(1000)
    check(5, tree.number() == 1077)

  be got_shared(tree: Tree val) => check(6, tree.number() == 88)
