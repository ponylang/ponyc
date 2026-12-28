use collections = "collections"

trait SC09Base
  fun hello(): String =>
    let hi = collections.Map[String, String]
    hi.insert("hello", "world!")
    try hi("hello")? else "" end
