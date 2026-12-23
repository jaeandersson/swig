%module(directors="1") java_guest_merge_return

// Overloads with the same Java erasure which return different proxy classes cannot be merged

%include <javaguest.swg>


%{
#include <vector>
%}

%define %guest_list(T, PRECEDENCE)
%typemap(jni) const std::vector<T> & "jobject"
%typemap(jtype) const std::vector<T> & "Object"
%typemap(jstype) const std::vector<T> & "java.util.List<T>"
%typemap(javain) const std::vector<T> & "$javainput"
%typemap(in) const std::vector<T> & (std::vector<T> tmp) "$1 = &tmp;"
%typemap(typecheck, precedence=PRECEDENCE) const std::vector<T> & {
  void *p = 0;
  $1 = SWIG_JavaGuestIsList($input) && SWIG_JavaGuestListSize($input) == 1 &&
       SWIG_IsOK(SWIG_ConvertPtr(SWIG_JavaGuestListGet($input, 0), &p, $descriptor(T *), 0));
}
%enddef

%guest_list(First, 1)
%guest_list(Second, 2)

%inline %{
struct First {
  int id() { return 1; }
};
struct Second {
  int id() { return 2; }
};
First *pick(const std::vector<First> &) { static First x; return &x; }
Second *pick(const std::vector<Second> &) { static Second x; return &x; }
%}
