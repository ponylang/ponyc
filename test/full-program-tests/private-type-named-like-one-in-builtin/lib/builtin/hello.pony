primitive _ToString
  fun hello(): String => "hello from the package"

primitive Hello
  fun apply(): String => _ToString.hello()
