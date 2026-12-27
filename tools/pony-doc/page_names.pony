use "collections"

primitive PageNames
  """
  Gives each package the name that its pages start with. That's the name of the
  package, unless an earlier package would get the same files. Then a number
  makes it unique: for `a-b` and `a/b`, the names are `a-b` and `a/b-2`. A
  numbered name is never the one that another package would have without a
  number.
  """
  fun apply(packages: Array[String] box): Array[String] iso^ =>
    """
    The page name of each package, in the same order.
    """
    let own = Set[String]
    for package in packages.values() do
      own.set(PathSanitize.replace_path_separator(package))
    end

    let used = Set[String]
    let names = recover iso Array[String](packages.size()) end

    for package in packages.values() do
      var name = package
      var key = PathSanitize.replace_path_separator(name)

      if used.contains(key) then
        var number: USize = 1
        repeat
          number = number + 1
          name = package + "-" + number.string()
          key = PathSanitize.replace_path_separator(name)
        until (not used.contains(key)) and (not own.contains(key)) end
      end

      used.set(key)
      names.push(name)
    end

    names
