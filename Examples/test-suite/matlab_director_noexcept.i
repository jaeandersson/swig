%module(directors="1") matlab_director_noexcept

%feature("director") B;

%{
#if __cplusplus >= 201103L
#define NOEXCEPT noexcept
#else
#define NOEXCEPT
#endif
%}
%define NOEXCEPT noexcept %enddef
%inline %{
struct B { virtual ~B() {} virtual int id() NOEXCEPT { return 1; } int call() { return id(); } };
%}
