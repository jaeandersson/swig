a = matlab_disown.A();
h = matlab_disown.Holder();
h.take(a);
assert(a.get() == 7)
clear a
assert(h.a.get() == 7)
