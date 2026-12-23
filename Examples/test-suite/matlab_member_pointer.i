%module(directors="1") matlab_member_pointer


%inline %{
struct S { int add(int a) { return a + 1; } };
typedef int (S::*MP)(int);
MP getp() { return &S::add; }
int callp(S &s, MP p, int a) { return (s.*p)(a); }
%}
