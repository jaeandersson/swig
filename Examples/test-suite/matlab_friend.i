%module(directors="1") matlab_friend


%inline %{
struct F { int x; F() : x(5) {} friend int peek(F &f) { return f.x; } int own() { return x; } };
%}
