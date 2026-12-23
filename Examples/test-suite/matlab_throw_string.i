%module(directors="1") matlab_throw_string

%catches(const char *) bad();

%inline %{
void bad() { throw "the reason"; }
%}
