%module(directors="1") java_guest_merge_throws

// A method merged from overloads with the same Java erasure declares the exceptions of all of them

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

%typemap(throws, throws="java.io.IOException") Failure {
  jclass c = jenv->FindClass("java/io/IOException");
  if (c) jenv->ThrowNew(c, "failure");
  return $null;
}
%catches(Failure) run(const std::vector<Second> &);
%catches(Failure) Runner::Runner(const std::vector<Second> &);

%inline %{
struct First {};
struct Second {};
struct Failure {};
int run(const std::vector<First> &) { return 1; }
int run(const std::vector<Second> &) { throw Failure(); }
struct Runner {
  int id;
  Runner(const std::vector<First> &) : id(1) {}
  Runner(const std::vector<Second> &) : id(2) { throw Failure(); }
};
%}
