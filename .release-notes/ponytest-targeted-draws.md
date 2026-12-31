## Fix how PonyTest changes targeted samples

When you use `h.target`, PonyTest can change a previous sample to search for a higher score. If a generator skipped a float from that sample, PonyTest could use the unused value to decide which choices to change or how far to move a float.

PonyTest now draws fresh random values for both decisions. With the same seed, you might see different targeted samples than you saw before the fix.
