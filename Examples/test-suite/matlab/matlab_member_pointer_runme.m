p = matlab_member_pointer.getp();
assert(ischar(p))
assert(matlab_member_pointer.callp(matlab_member_pointer.S(), p, 4) == 5)
