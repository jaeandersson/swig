s = matlab_abstract.make();
assert(s.area() == 4)
s = matlab_abstract.Square();
assert(s.area() == 4)
d = matlab_abstract_derived();
assert(d.call() == 42)
