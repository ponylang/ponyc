## Fix reading a field through a type parameter that has an intersection as its constraint or that an `iftype` narrows

If the constraint of a type parameter is a class, you can read the class's fields through the type parameter. But if the constraint was an intersection with the class in it, or if an `iftype` narrowed that type parameter, `ponyc` gave the error "couldn't find 'text'":

```pony
class Page
  let text: String

  new create(text': String) =>
    text = text'

primitive Read
  fun apply[A: Page #any](page: A): String =>
    iftype A <: Page #read then
      page.text
    else
      "can't read it"
    end

  fun both[A: (Page #read & Any #read)](page: A): String =>
    page.text

actor Main
  new create(env: Env) =>
    env.out.print(Read[Page ref](Page("text")))
```

This program now compiles.
