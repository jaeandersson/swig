%module(directors="1") matlab_constructor_rename

%rename(fromTwo) R::R(int, int);
%rename(fromOne) Only::Only(int);

%inline %{
struct R { int x; R() : x(1) {} R(int a, int b) : x(a + b) {} };
struct Only { int x; Only(int a) : x(a) {} };
%}
