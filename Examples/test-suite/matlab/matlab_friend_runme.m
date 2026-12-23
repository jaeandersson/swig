f = matlab_friend.F();
assert(matlab_friend.peek(f) == 5)
assert(f.own() == 5)
