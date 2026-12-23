%module(directors="1") matlab_disown

%apply SWIGTYPE *DISOWN {A *DISOWN};

%inline %{
struct A { int v; A() : v(7) {} int get() { return v; } };
struct Holder {
  A *a;
  Holder() : a(0) {}
  ~Holder() { delete a; }
  void take(A *DISOWN) { a = DISOWN; }
};
%}
