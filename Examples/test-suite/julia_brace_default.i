/* A default argument written as {} is a default-constructed value, as T() is:
   the shorter Julia arity exists. */
%module julia_brace_default

/* defaults are kept as values, not expanded into overloads by SWIG */
%feature("compactdefaultargs");

%include <std_vector.i>

%inline %{
#include <vector>
struct Settings {
  int n;
  Settings() : n(3) {}
};
int n_values(const std::vector<double>& v = {}) { return (int)v.size(); }
int add_n(int a, const Settings& s = {}) { return a + s.n; }
%}
