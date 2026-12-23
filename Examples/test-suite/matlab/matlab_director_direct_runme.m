b = matlab_director_direct.B();
assert(~matlab_director_direct.is_director(b))
assert(b.call() == 1)
d = matlab_director_direct_derived();
assert(matlab_director_direct.is_director(d))
assert(d.call() == 42)
