%module(directors="1") java_guest_int_range

// Boxed integers which do not fit are rejected

%include <javaguest.swg>

%define %boxed(T)
%typemap(jni) T "jobject"
%typemap(jtype) T "Object"
%typemap(jstype) T "Object"
%typemap(javain) T "$javainput"
%typemap(javaout) T { return $jnicall; }
%typemap(in, fragment=SWIG_AsVal_frag(T)) T {
  if (!SWIG_IsOK(SWIG_AsVal(T)($input, &$1))) SWIG_exception_fail(SWIG_TypeError, "expected " #T);
}
%typemap(out, fragment=SWIG_From_frag(T)) T { $result = SWIG_From(T)($1); }
%enddef

%boxed(int)
%boxed(unsigned int)
%boxed(unsigned long long)

%inline %{
int same_int(int x) { return x; }
unsigned int same_unsigned(unsigned int x) { return x; }
unsigned long long same_unsigned64(unsigned long long x) { return x; }
%}
