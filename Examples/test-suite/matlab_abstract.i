%module(directors="1") matlab_abstract

%feature("director") Base;

%inline %{
struct Shape { virtual ~Shape() {} virtual double area() = 0; };
struct Square : Shape { double area() { return 4; } };
Shape *make() { return new Square(); }
struct Base { virtual ~Base() {} virtual int id() = 0; int call() { return id(); } };
%}
