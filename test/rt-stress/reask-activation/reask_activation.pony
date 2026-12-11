"""
Re-ask activation check.

Makes a busy scheduler thread ask every passive thread for help while
there is nothing for those threads to do, then starts parallel work and
checks that the work spreads past the busy thread.
"""
