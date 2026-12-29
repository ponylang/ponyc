## Move objects passed in tuples to the stack when the called method isn't inlined

In release builds, `ponyc` moves a newly allocated object to the stack when no other code keeps a reference to it. When a method placed a new object inside a tuple and passed that tuple to a method that was not inlined, `ponyc` left the object on the heap even when the called method kept no reference to it. In a `\noalloc\` method, that caused linking to fail with a heap allocation error.

`ponyc` now moves such an object to the stack for direct calls when it can inspect the called method and verify that the method keeps no reference to the object. In a `\noalloc\` method, these calls now link without a heap allocation error.
