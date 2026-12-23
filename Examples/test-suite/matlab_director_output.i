%module(directors="1") matlab_director_output

%include <typemaps.i>
%feature("director") B;
%typemap(directorargout) int *OUTPUT "*$1 = (int)mxGetScalar($result);"

%inline %{
struct B {
  virtual ~B() {}
  virtual int f(int *OUTPUT) { *OUTPUT = 2; return 1; }
  int call() { int o = 0; int r = f(&o); return 10 * r + o; }
};
%}
