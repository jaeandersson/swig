%module(directors="1") matlab_director_direct

%feature("director") B;

%inline %{
struct B { virtual ~B() {} virtual int id() { return 1; } int call() { return id(); } };
bool is_director(B *b) { return dynamic_cast<Swig::Director *>(b) != 0; }
%}
