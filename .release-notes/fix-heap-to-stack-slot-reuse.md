## Fix a compiler optimization bug that could make a loop read the wrong object

In an optimized build, a loop that keeps an earlier iteration's object in a field could read the wrong object. The bug is now fixed.
