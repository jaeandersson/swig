%module java_no_factory

// The module class has no methods named like the classes without guest objects

%inline %{
struct Item {
  int n;
  Item(int n) : n(n) {}
};
%}
