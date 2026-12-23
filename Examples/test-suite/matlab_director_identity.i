%module(directors="1") matlab_director_identity

%feature("director") B;

%inline %{
struct B { virtual ~B() {} virtual int id() { return 1; } int call() { return id(); } };
struct A { B *same(B *b) { return b; } };
%}
