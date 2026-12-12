## Fix crashes when finalisers create objects whose finalisers allocate

When an actor was destroyed, or when primitive finalisers ran at shutdown, a finaliser could create an object with a finaliser of its own. If that object's finaliser also allocated, the program could crash, and some of those finalisers never ran. Now every pending finaliser runs when an actor is destroyed or primitive finalisers run, including the finalisers of objects that other finalisers create, and none of them crashes the program.
