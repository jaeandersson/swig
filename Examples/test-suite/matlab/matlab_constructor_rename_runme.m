r = matlab_constructor_rename.R();
assert(r.x == 1)
r = matlab_constructor_rename.R.fromTwo(3, 4);
assert(isa(r, 'matlab_constructor_rename.R'))
assert(r.x == 7)
r = matlab_constructor_rename.Only.fromOne(3);
assert(r.x == 3)
