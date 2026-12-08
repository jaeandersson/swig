/* javascript.swg
 *
 * Typemap library for the -javascript -wasm engine. Uses SWIG's STANDARD typemap
 * names (in / out / freearg / ctype) so existing SWIG library files
 * (`Lib/typemaps/std_string.swg`, etc.) can be %include'd without
 * modification by users.
 *
 * Each wrapped function emits a wasm-exported C function with the shape:
 *
 *    EMSCRIPTEN_KEEPALIVE <ret_ctype> swig_foo(<in_ctype>0 obj0, <in_ctype>1 obj1, ...) {
 *      T0 arg1; T1 arg2; ...;     // C++ locals
 *      <in typemap body>:         // populates argN from objN
 *        arg1 = std::string(obj0);   // example for std::string
 *      ResultType result;
 *      result = call(arg1, arg2, ...);
 *      <out typemap body>:        // converts result -> _outv
 *        char* __buf = malloc(...); memcpy(...); _outv = __buf;
 *      <freearg blocks>           // cleanup, if any
 *      return _outv;
 *    }
 *
 * Placeholders SWIG auto-substitutes during Swig_typemap_attach_parms:
 *   $1, $1_type, $1_ltype, $1_name      <- the C++ local (lname=arg<N>)
 *   $argnum                             <- parameter index
 * The wasm_js module post-substitutes:
 *   $input    <- C-API input variable (e.g. "obj0")
 *   $result   <- C-API output variable (e.g. "_outv")
 *   $call     <- inside JS-side typemaps, the wasm call expression
 *
 * The JS-side conversions (jsin/jsarg/jsfree/jsout) live below in
 * wasm_js-specific typemap names; SWIG has no standard equivalent
 * because the JS proxy is unique to this backend.
 */

%insert("header") %{
#include <emscripten.h>
#include <cstdlib>
#include <cstring>
#include <string>
%}

// SWIG-level director-fail macros.  Expanded by SWIG into the typemap
// body when a `directorin` / `directorout` body uses `%dirout_fail(...)`.
// Matches the definitions in `<typemaps/swigtypemaps.swg>` (which we don't
// %include because it would also drag in generic SWIGTYPE directorin/out
// bodies targeting mxArray/PyObject signatures).  Calls `SWIG_DirOutFail` /
// `SWIG_ErrorType` from `Lib/javascript/wasm/javascriptrun.swg`.
#define %outfail_fmt(_type)            "in output value of type '"_type"'"
#define %outnullref_fmt(_type)         "null reference " %outfail_fmt(_type)
#define %default_code(code)            SWIG_ArgError(code)
#define %dirout_fail(code, type)       SWIG_DirOutFail(%default_code(code), %outfail_fmt(type))
#define %dirout_nullref(type)          SWIG_DirOutFail(SWIG_NullReferenceError, %outnullref_fmt(type))

// SWIG_ArgError default: identity passthrough (matches the matlab/python pattern
// when no per-arg numbering is needed).  Wrap in #ifndef so user .i files can
// override.
%insert("header") %{
#ifndef SWIG_ArgError
#define SWIG_ArgError(r)   (r)
#endif
%}

// Pull in the SWIG runtime: swigrun.swg (swig_type_info etc.) +
// swigerrors.swg + javascriptrun.swg (SWIG_ConvertPtr / SWIG_NewPointerObj
// as identity casts).  The runtime block is emitted before the wrappers
// in javascript_wasm.cxx::top().
%include <javascriptruntime.swg>

// Argout support: %append_output is invoked from `argout` typemap bodies
// (e.g. an interface's `T &OUTPUT` typemap producing
// `%append_output(swig::from(*$1))`).  For wasm-js we collect
// outputs into a fixed-size local array `_argouts[]` declared by the
// codegen in javascript_wasm.cxx::cpp_call_body; the wrapper packs them into
// the return.  Single-output case: wrapper directly returns `_argouts[0]`
// as `void*`.  Multi-output: wrapper returns a heap-allocated `void**`.
%define %append_output(X)
_argouts[_argout_idx++] = (void*)(X);
%enddef

// %stub_* macros (python-target's stub-emission primitives) declared as
// no-ops under -javascript -wasm -- the auto-generator in javascript_wasm.cxx picks
// up `pystub_in`/`pystub_out` typemap attrs instead.  Loaded
// unconditionally so an interface's %stub_alias_in / %stub_method calls
// don't error out.
%include <javascriptuserdir.swg>

// %jscode -- target-language code-injection alias, mirroring
// `%pythoncode` / `%matlabcode`.  Routes to the global %insert("js")
// slot today; see javascript_wasm.cxx's TODO about wiring it inside %extend
// blocks so a future `%extend Foo { %jscode %{ ... %} }` lands in the
// emitted class body.  For now the syntactic alias still helps users
// `grep` and conveys intent at the .i level.
#define %jscode  %insert("js")

// Fragment-name machinery and the primitive SWIG_AsVal / SWIG_From
// fragments (the swig::traits of std_common.i build on them).
%include <javascriptprimtypes.swg>

// ============================================================================
// std::string
// ============================================================================

%typemap(ctype) std::string, const std::string&, std::string& "const char*"

// Value: local is std::string, typemap assigns directly.
// `pystub_in="str"` lets the -stubs emitter render std::string params as
// `string` in TypeScript .d.ts (the std::string typemaps live here, so
// they carry the stub annotation too).
%typemap(in, tsstub_in="string") std::string %{ $1 = std::string($input); %}

// Reference: parm_prologue declared `std::string* arg<N>;` and SWIG wraps
// the body in a per-parm { } block.  The temp std::string MUST live at
// function scope, not inside that block — otherwise it's destroyed before
// the C++ call and arg<N> dangles.  SSO masks this for short strings;
// heap-allocated long strings dereference freed memory and return junk
// (e.g. allocator free-pattern bytes via name.size()).
//
// Use SWIG's local-variable typemap declaration `(std::string tmp$argnum)`
// so `tmp$argnum` lives at function scope outside the parm block.  Suffix
// with $argnum so multiple string parms don't shadow each other.
// Multi-pattern + `(T m)` locals: GRAMMAR QUIRK — the (T m) only
// attaches to the IMMEDIATELY PRECEDING pattern (per typemap_parm in
// parser.y).  To get locals on BOTH patterns, repeat per pattern.
// Then javascript_wasm.cxx::parm_prologue mangles `m` -> `m<argnum>` per
// parm position so multi-string-arg methods don't collide.
%typemap(in, tsstub_in="string") const std::string& (std::string m), std::string& (std::string m) %{
  m = std::string($input);
  $1 = &m;
%}

// Value return: $1 is a std::string (declared `std::string result;`).
%typemap(out, tsstub_out="string") std::string %{
  {
    char* __buf = (char*)malloc($1.size() + 1);
    memcpy(__buf, $1.c_str(), $1.size() + 1);
    $result = __buf;
  }
%}

// Reference return: javascript_wasm.cxx's cpp_call_body declares `result` as
// `std::string*` (via SwigType_ltype), so $1 is `std::string*`.  Deref
// before reading.
%typemap(out, tsstub_out="string") const std::string&, std::string& %{
  {
    char* __buf = (char*)malloc($1->size() + 1);
    memcpy(__buf, $1->c_str(), $1->size() + 1);
    $result = __buf;
  }
%}

// JS side: stringToUTF8 into a malloc'd buffer; free after the call.
%typemap(jsin) std::string, const std::string&, std::string& %{
      const __nps$argnum = M.lengthBytesUTF8($input);
      const __ps$argnum  = M._malloc(__nps$argnum + 1);
      M.stringToUTF8($input, __ps$argnum, __nps$argnum + 1);
%}
%typemap(jsarg)  std::string, const std::string&, std::string& "__ps$argnum"
%typemap(jsfree) std::string, const std::string&, std::string& %{
      M._free(__ps$argnum);
%}
%typemap(jsout) std::string, const std::string&, std::string&
"(()=>{const __p=$call;const __s=M.UTF8ToString(__p);M._free(__p);return __s;})()"

// ============================================================================
// char* — a JS string; a returned buffer stays owned by C++
// ============================================================================

%typemap(ctype) char*, const char* "const char*"
%typemap(in, tsstub_in="string") char*, const char* %{ $1 = ($1_ltype)$input; %}
%typemap(out, tsstub_out="string | null") char*, const char* %{ $result = $1; %}
%typemap(jsin) char*, const char* %{
      const __nps$argnum = M.lengthBytesUTF8($input);
      const __ps$argnum  = M._malloc(__nps$argnum + 1);
      M.stringToUTF8($input, __ps$argnum, __nps$argnum + 1);
%}
%typemap(jsarg) char*, const char* "__ps$argnum"
%typemap(jsfree) char*, const char* %{
      M._free(__ps$argnum);
%}
%typemap(jsout) char*, const char* "(()=>{const __p=$call;return __p?M.UTF8ToString(__p):null;})()"

// ============================================================================
// bool — round-trip through int for clean 0/1 across the wasm boundary
// ============================================================================

%typemap(ctype) bool "int"
%typemap(in)    bool %{ $1 = ($input) ? true : false; %}
%typemap(out)   bool %{ $result = ($1) ? 1 : 0; %}
%typemap(jsout) bool "(!!($call))"

// ============================================================================
// long long / unsigned long long (and their typedefs) are JS numbers: exact up
// to 2^53, a RangeError beyond, the type's limits as -Infinity / Infinity (as
// MATLAB has doubles).  The wasm ABI carries them as i64 (BigInt), so arguments
// convert with __i64_in / __u64_in (a bigint is taken too) and results with
// __int_out.
// ============================================================================

%typemap(jsarg) long long, const long long&, long long& "__i64_in($input)"
%typemap(jsarg) unsigned long long, const unsigned long long&, unsigned long long& "__u64_in($input)"
%typemap(jsout) long long, const long long&, unsigned long long, const unsigned long long& "__int_out($call)"
// d.ts: int64 is a number; as an argument a bigint is taken too
%insert("stubs") %{
export type int64 = number;
export type _int64 = number | bigint;
%}
%ts_alias_in(int64)

// The standard integer typedefs of wasm32, so they are the numbers they are
typedef unsigned long size_t;
typedef long ptrdiff_t;

// 32-bit integers (long too, in wasm32) take a bigint as well, as Number
%typemap(jsarg) int, const int&, unsigned int, const unsigned int&,
               long, const long&, unsigned long, const unsigned long&,
               short, const short&, unsigned short, const unsigned short&,
               signed char, const signed char&, unsigned char, const unsigned char&
               "Number($input)"
// Enums are 32-bit too, whatever JS type their constants have
%typemap(jsarg) enum SWIGTYPE, const enum SWIGTYPE& "Number($input)"

// ============================================================================
// Typecheck precedences of the primitive types: as in the other targets they
// order the overloads of a dispatcher, most specific first (the checks
// themselves are typeof tests in the generated JS)
// ============================================================================

%typecheck(SWIG_TYPECHECK_BOOL) bool, const bool& "";
%typecheck(SWIG_TYPECHECK_INT8) signed char, const signed char& "";
%typecheck(SWIG_TYPECHECK_UINT8) unsigned char, const unsigned char& "";
%typecheck(SWIG_TYPECHECK_INT16) short, const short& "";
%typecheck(SWIG_TYPECHECK_UINT16) unsigned short, const unsigned short& "";
%typecheck(SWIG_TYPECHECK_INT32) int, const int&, long, const long& "";
%typecheck(SWIG_TYPECHECK_UINT32) unsigned int, const unsigned int&, unsigned long, const unsigned long& "";
%typecheck(SWIG_TYPECHECK_INT64) long long, const long long& "";
%typecheck(SWIG_TYPECHECK_UINT64) unsigned long long, const unsigned long long& "";
%typecheck(SWIG_TYPECHECK_FLOAT) float, const float& "";
%typecheck(SWIG_TYPECHECK_DOUBLE) double, const double& "";
%typecheck(SWIG_TYPECHECK_STRING) std::string, const std::string&, char*, const char* "";

// ============================================================================
// %wasm_vec(T, NAME) — JS-side `Array <-> XVector` autoconversion typemaps
// ============================================================================
//
// Users only ever pass / receive plain JS arrays.  The internal
// `NameVector` proxy class is a SWIG implementation detail.  The four
// jsin/jsarg/jsfree/jsout typemaps emitted by this macro handle:
//
//   - INPUT:  jsin builds a temp XVector from a JS array;
//             jsarg passes the temp's pointer;
//             jsfree deletes the temp.
//   - OUTPUT: jsout drains the wasm-returned XVector into a JS array
//             via __vec_to_arr (helper emitted in f_js_pre).
//
// Invoke right after each `%template(NameVector) std::vector<T>;` so the
// JS class name is statically available.
%define %wasm_vec(T, NAME)
%typemap(jsin) std::vector<T>, const std::vector<T>&, std::vector<T>& %{
      let __vp$argnum = $input;
      let __vown$argnum = false;
      if (Array.isArray($input)) {
        __vp$argnum = new NAME();
        __vown$argnum = true;
        for (const __x of $input) __vp$argnum.push_back(__x);
      }
%}
%typemap(jsarg) std::vector<T>, const std::vector<T>&, std::vector<T>& "__unwrap(__vp$argnum)"
%typemap(jsfree) std::vector<T>, const std::vector<T>&, std::vector<T>& %{
      if (__vown$argnum && __vp$argnum.delete) __vp$argnum.delete();
%}
// Vector returns: swig::from<std::vector<T> > builds a JS array
%typemap(jsout) std::vector<T>, const std::vector<T>&, std::vector<T>&
"__from_handle($call)"

// Register NAME as the JS class of std::vector<T>: a NAME proxy converts as its vector
%fragment("WasmJSClassName");
%insert("header") %{
namespace swig {
  template<> struct wasm_js_class_name< std::vector< T > > {
    static const char* get() { return #NAME; }
  };
}
%}
%enddef


// %wasm_std_vector(T, NAME): NAME wraps std::vector<T>, and a JS array, typed array
// or NAME converts to it; a returned vector is a JS array
%define %wasm_std_vector(T, NAME)
%template(NAME) std::vector<T>;
%typemap(ctype) std::vector<T>, const std::vector<T>&, std::vector<T>& "EM_VAL"
%typemap(in, tsstub_in="NAME | any[] | ArrayBufferView", fragment=SWIG_Traits_frag(std::vector<T>), noblock=1) const std::vector<T>& (std::vector<T> *ptr = 0, int res = 0), std::vector<T>& (std::vector<T> *ptr = 0, int res = 0) {
  res = swig::asptr($input, &ptr);
  if (!SWIG_IsOK(res) || !ptr) SWIG_exception_fail(SWIG_TypeError, "argument $argnum of type '$1_type'");
  $1 = ptr;
}
%typemap(freearg, noblock=1) const std::vector<T>&, std::vector<T>& { if (SWIG_IsNewObj(res$argnum)) delete $1; }
%typemap(in, tsstub_in="NAME | any[] | ArrayBufferView", fragment=SWIG_Traits_frag(std::vector<T>), noblock=1) std::vector<T> (std::vector<T> *ptr = 0, int res = 0) {
  res = swig::asptr($input, &ptr);
  if (!SWIG_IsOK(res) || !ptr) SWIG_exception_fail(SWIG_TypeError, "argument $argnum of type '$1_type'");
  $1 = *ptr;
  if (SWIG_IsNewObj(res)) delete ptr;
}
%typemap(out, tsstub_out="any[]", fragment=SWIG_Traits_frag(std::vector<T>)) std::vector<T> %{ $result = swig::from($1); %}
%typemap(out, tsstub_out="any[]", fragment=SWIG_Traits_frag(std::vector<T>)) const std::vector<T>&, std::vector<T>& %{ $result = swig::from(*$1); %}
%typemap(typecheck, precedence=SWIG_TYPECHECK_POINTER, fragment=SWIG_Traits_frag(std::vector<T>), noblock=1) std::vector<T>, const std::vector<T>&, std::vector<T>& {
  $1 = swig::check<std::vector<T> >($input) ? 1 : 0;
}
%wasm_vec(T, NAME)
%enddef

// ============================================================================
// Director (C++ <-> JS) typemaps for primitives.
// ============================================================================
//
// Wire contract enforced by javascript_wasm.cxx::classDirectorMethod:
//
//   directorin body  : ASSIGNS to `$input` (an `EM_VAL` local declared by
//                      the language module) from `$1` (the C++ value).
//                      Produce the EM_VAL via `emscripten::val::release_ownership()`.
//
//   directorout body : READS `$input` (an `EM_VAL` released from the
//                      JS return val) and ASSIGNS `$result` (a C++ local
//                      declared by the language module via SwigType_lstr).
//                      Wrap with `emscripten::val::take_ownership($input)`
//                      to operate on it as an emscripten::val.
//
// An interface's own classes (and vectors of them) get per-type
// directorin/directorout typemaps in its .i file so the JS side receives
// proper proxy class instances (via M.__wrap_<C>) instead of raw {_ptr}
// carriers.

%typemap(directorin) bool %{
  $input = emscripten::val(static_cast<bool>($1)).release_ownership();
%}
%typemap(directorout) bool %{
  $result = emscripten::val::take_ownership($input).as<bool>();
%}

%typemap(directorin) int, long, long long, unsigned int, unsigned long, unsigned long long %{
  $input = SWIG_WASMJS_FromNumber($1);
%}
// JS callers may return either a Number (5) or a BigInt (5n) for
// integer-typed virtuals.  Probe typeOf and dispatch -- embind rejects
// mismatched wire types if we pick the wrong one.
%typemap(directorout) int, long, long long, unsigned int, unsigned long, unsigned long long %{
  {
    emscripten::val __v = emscripten::val::take_ownership($input);
    if (__v.typeOf().as<std::string>() == "bigint") {
      $result = static_cast<$1_ltype>(__v.as<long long>());
    } else {
      $result = static_cast<$1_ltype>(__v.as<double>());
    }
  }
%}
%typemap(directorin) std::string, const std::string& %{
  $input = emscripten::val(std::string($1)).release_ownership();
%}
%typemap(directorout) std::string %{
  $result = emscripten::val::take_ownership($input).as<std::string>();
%}
