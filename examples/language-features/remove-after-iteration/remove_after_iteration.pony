"""
Remove entries from a map after a loop finishes.

Removing an entry while the loop visits the map can make it skip another
entry. This example enables the pony-lint rule
`safety/mutation-during-iteration`. To see the diagnostic, replace
`sold_out.push(name)` with `stock.remove(name)?` inside a `try` block.
"""
