class RenameUnnamed
  let count: U32
  new create(count': U32 = 0) => count = count'
  fun add(that: RenameUnnamed box): U32 => count + that.count
  fun apply(): U32 => count
  fun has_next(): Bool => false
  fun next(): U32 => count
  fun dispose() => None

primitive RenameAddedMethods

class RenameUnnamedUser
  fun use_all(): U32 =>
    let one = RenameUnnamed(1)
    for item in RenameUnnamed.create() do
      item.string()
    end
    with resource = RenameUnnamed do
      resource.dispose()
    end
    if RenameAddedMethods.eq(RenameAddedMethods) then
      one()
    else
      one + one
    end

  fun apply_later(one: RenameUnnamed): U32 =>
    let later = one~add(one)
    later()

class RenameWords
  fun op_and(that: RenameWords box): Bool => true
  fun op_or(that: RenameWords box): Bool => false

class RenameWordsUser
  fun use_words(one: RenameWords, two: (RenameWords | None)): Bool =>
    match two
    | let found: RenameWords => found and one
    else
      one or one
    end

  fun use_variables() =>
    with dispose_all = RenameUnnamed do dispose_all.next() end
    with dispose = RenameUnnamed do dispose.next() end
    let next = [as U32: 1]
    let has_next = next
    for number in next.values() do number.string() end
    for number in has_next.values() do number.string() end
    var later = RenameUnnamed
    later = RenameUnnamed(2)
    later()
