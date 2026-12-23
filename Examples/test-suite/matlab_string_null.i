%module(directors="1") matlab_string_null

%include <std_string.i>

%inline %{
int len(const std::string &s) { return (int)s.size(); }
std::string same(const std::string &s) { return s; }
%}
