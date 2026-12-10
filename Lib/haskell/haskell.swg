/* -----------------------------------------------------------------------------
 * haskell.swg
 *
 * Typemap library for the -haskell target (UTL based, values cross as SwigRV*).
 * ----------------------------------------------------------------------------- */

%include <typemaps/swigmacros.swg>
%include <typemaps/fragments.swg>
%insert(runtime) %{
#define SWIG_GUEST_NIL_NAME "Nothing"
%}
%include <guest/guestruntime.swg>
%insert(initbeforefunc) "haskellapi.swg"
/* Haskell side of the runtime, spliced into the generated Internal module */
%insert(hsruntime) "hsrun.hs"
%include <guest/guesttypemaps.swg>

%define %docstring %feature("docstring") %enddef

/* Haskell types: hstype is returned, hsaccept lists the Haskell types accepted ("Any": anything) */
%typemap(hstype) double, float "Double"
%typemap(hsaccept) double, float "Double | Int"
%typemap(hstype) bool "Bool"
%typemap(hsaccept) bool "Bool"
%typemap(hstype) signed char, unsigned char, short, unsigned short, int, unsigned int, long, unsigned long, long long, unsigned long long, size_t, std::size_t "Int"
%typemap(hsaccept) signed char, unsigned char, short, unsigned short, int, unsigned int, long, unsigned long, long long, unsigned long long, size_t, std::size_t "Int"
%typemap(hstype) std::string, char "String"
%typemap(hsaccept) std::string, char "String"
%typemap(hstype) void "()"
