/* A string-keyed map takes a Julia dict with String or Symbol keys, or a NamedTuple;
   a raw Julia object returned null reads as nothing. */
%module julia_map_keys

%include <std_string.i>
%include <std_map.i>

/* the map crosses as a Julia value, converted by the std::map traits */
%typemap(ctype) const std::map<std::string, int>& "jl_value_t*"
%typemap(jltype) const std::map<std::string, int>& "Any"
%typemap(jlparam) const std::map<std::string, int>& "Any"
%typemap(in, fragment="StdMapTraits", fragment=SWIG_Traits_frag(std::string), fragment=SWIG_Traits_frag(int))
    const std::map<std::string, int>& (std::map<std::string, int>* ptr = 0, int res = 0) {
  res = swig::asptr($input, &ptr);
  if (!SWIG_IsOK(res) || !ptr) SWIG_exception_fail(SWIG_TypeError, "Failed to convert input $argnum to a map.");
  $1 = ptr;
}
%typemap(freearg) const std::map<std::string, int>& "if (SWIG_IsNewObj(res$argnum)) delete ptr$argnum;"

%inline %{
#include <map>
#include <string>
int sum_values(const std::map<std::string, int>& m) {
  int s = 0;
  for (std::map<std::string, int>::const_iterator it = m.begin(); it != m.end(); ++it) s += it->second;
  return s;
}
std::string key_list(const std::map<std::string, int>& m) {
  std::string s;
  for (std::map<std::string, int>::const_iterator it = m.begin(); it != m.end(); ++it) s += it->first;
  return s;
}
jl_value_t* null_object() { return 0; }
jl_value_t* same_object(jl_value_t* x) { return x; }
%}
