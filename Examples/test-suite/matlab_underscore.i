%module(directors="1") matlab_underscore


%inline %{
struct _Foo { int x; };
int _bar(int a) { return a; }
%}
