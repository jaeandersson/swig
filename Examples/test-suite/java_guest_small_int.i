%module(directors="1") java_guest_small_int

// SWIG_AsVal and SWIG_From of the integers smaller than int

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

%boxed(signed char)
%boxed(unsigned char)
%boxed(short)
%boxed(unsigned short)

%inline %{
signed char same_schar(signed char x) { return x; }
unsigned char same_uchar(unsigned char x) { return x; }
short same_short(short x) { return x; }
unsigned short same_ushort(unsigned short x) { return x; }
%}
