interface val _Greeter
  """
  Greets someone by name.
  """
  fun greet(name: String): String

primitive _Formal
  """
  Has a `greet` with the same parameters as the one of `_Greeter`.
  """
  fun greet(name: String): String => "Good evening, " + name + "."

primitive _Friendly
  """
  Has a `greet` with an optional second argument.
  """
  fun greet(name: String, wave: Bool = true): String =>
    "Hi " + name + "!" + (if wave then " o/" else "" end)
