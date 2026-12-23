d = matlab_director_identity_derived();
a = matlab_director_identity.A();
s = a.same(d);
assert(isa(s, 'matlab_director_identity_derived'))
assert(s.id() == 42)
assert(d.call() == 42)
b = matlab_director_identity.B();
r = a.same(b);
assert(r.id() == 1)
