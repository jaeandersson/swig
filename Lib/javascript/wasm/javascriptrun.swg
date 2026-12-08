/* javascriptrun.swg -- wasm-js runtime glue.  Raw C++ included
   verbatim into the "runtime" slot of the generated wrapper via
   %insert(runtime) "javascriptrun.swg".

   Defines the language-specific SWIG runtime entry points expected by
   the SWIG standard typemap library.  Mirrors matlabrun.swg but
   skips the SwigPtr chain / SWIG_TypeCheck walk: wasm_js doesn't
   emit per-class swig_type_info tables -- the JS-side proxy class
   hierarchy enforces type integrity by class identity.

   Wire format:
     A wrapped object crosses the wasm boundary as an EM_VAL handle
     (an i32 index into Embind's value table).  This is the wasm-js
     analog of MATLAB's mxArray* and Python's PyObject*.  On the JS
     side, the SWIG proxy class instance carries a `_ptr` property
     (the underlying C++ pointer); SWIG_ConvertPtr below unwraps the
     val via emscripten::val and reads `_ptr` to recover that pointer.
     SWIG_NewPointerObj builds a JS object `{_ptr: <int>}` and returns
     its EM_VAL handle for the JS side to wrap in the proxy class. */

#include <emscripten/val.h>
#include <emscripten/bind.h>
#include <string>

/* val.h declares EM_VAL (and the underlying `struct _EM_VAL`) inside
   namespace emscripten.  Bring both into global scope so the rest of
   the generated wrapper -- and interface code that names the object
   type, as in `SWIG_WASMJS_Object *p` -- sees them as unqualified
   identifiers, mirroring the way matlab.cxx wrappers refer to plain
   `mxArray` / `mxArray*`. */
using emscripten::EM_VAL;
typedef ::emscripten::_EM_VAL SWIG_WASMJS_Object;

/* Thread-local-ish error slot.  wasm-js is single-threaded today, so
   plain statics suffice.  Every generated wrapper emits a `fail:` label
   that SWIG_fail / SWIG_exception_fail goto; the wrapper returns its
   zero-initialised sentinel (`_ret`, 0 / null EM_VAL / null pointer) on
   that path.  The JS side reads `_swig_last_error_*` after each call
   to surface the failure. */
static int  SWIG_lasterror_code = 0;
static std::string SWIG_lasterror_msg;

SWIGINTERN void SWIG_WASMJS_set_error(int code, const char *msg) {
  SWIG_lasterror_code = code;
  SWIG_lasterror_msg = msg ? msg : "";
}

/* The wrappers emit a `fail:` label after the regular return path
   (javascript_wasm.cxx::cpp_call_body).  goto-driven fast exit on conversion
   failure; the JS dispatcher checks _swig_last_error_code() after each
   call and throws. */
#define SWIG_fail                                       goto fail
#define SWIG_exception_fail(code, msg)                  do { SWIG_WASMJS_set_error((code), (msg)); goto fail; } while (0)
#define SWIG_exception(code, msg)                       do { SWIG_WASMJS_set_error((code), (msg)); goto fail; } while (0)
#define SWIG_Error(code, msg)                           do { SWIG_WASMJS_set_error((code), (msg)); } while (0)

#define SWIG_ConvertPtr(obj, pptr, type, flags)         SWIG_WASMJS_ConvertPtr(obj, (void**)(pptr), type, flags)
#define SWIG_ConvertPtrAndOwn(obj,pptr,type,flags,own)  SWIG_WASMJS_ConvertPtrAndOwn(obj, (void**)(pptr), type, flags, own)
#define SWIG_NewPointerObj(ptr, type, flags)            SWIG_WASMJS_NewPointerObj((void*)(ptr), type, flags)

#define SWIG_ConvertFunctionPtr(obj, pptr, type)        SWIG_ConvertPtr(obj, pptr, type, 0)
#define SWIG_NewFunctionPtrObj(ptr, type)               SWIG_NewPointerObj(ptr, type, 0)

#define SWIG_MODULE_CLIENTDATA_TYPE void*

/* JS-visible accessors.  Reading either clears the slot, so consecutive
   reads are well-defined (subsequent ones see 0 / ""). */
extern "C" EMSCRIPTEN_KEEPALIVE int swig_last_error_code(void) {
  int c = SWIG_lasterror_code;
  SWIG_lasterror_code = 0;
  return c;
}
extern "C" EMSCRIPTEN_KEEPALIVE const char* swig_last_error_msg(void) {
  return SWIG_lasterror_msg.c_str();
}

#ifndef SWIGINTERN
#define SWIGINTERN       static
#endif
#ifndef SWIGINTERNINLINE
#define SWIGINTERNINLINE static inline
#endif

/* A val viewing a handle owned by the caller (the handle stays valid afterwards) */
SWIGRUNTIMEINLINE emscripten::val SWIG_WASMJS_Borrow(EM_VAL h) {
  emscripten::internal::_emval_incref(h);
  return emscripten::val::take_ownership(h);
}

/* A wrapped object: a non-null JS object or callable carrying its own `_ptr` */
SWIGRUNTIMEINLINE bool SWIG_WASMJS_IsWrapped(const emscripten::val& v) {
  std::string ty = v.typeOf().as<std::string>();
  return (ty == "object" || ty == "function") && !v.isNull() && v.hasOwnProperty("_ptr");
}

/* Phase 3.2: cast-chain + types-array init lives in the wrappers block,
   wired up eagerly via a static-constructor object emitted by
   javascript_wasm.cxx.  No forward declaration needed here -- the wrappers
   block doesn't reach back into this runtime header. */

/* Val-based ConvertPtr.  $input arrives as an EM_VAL handle for a JS
   value -- typically a SWIG proxy instance carrying a `_ptr` property
   (the underlying C++ pointer) and a `_swig_type` tag on its prototype.
   Borrow ownership (take + release) so the caller's refcount is
   preserved across the peek.

   Phase 3.2: when `type` is non-null, validate type identity by walking
   the cast chain (type->cast) and matching against the val's
   `_swig_type` tag.  This enables dispatcher probes like
   swig_can_Sparsity(MX_inst) to correctly return 0 (no match) instead
   of accepting any proxy by virtue of having a `_ptr`.

   Phase 4.3: when the proxy's from-type differs from the requested
   `type`, ALSO invoke the cast-chain converter to apply C++
   inheritance offset adjustment.  Without this, multi-inheritance
   hierarchies where an intermediate base is non-polymorphic produce
   wrong-offset pointers (e.g. a non-polymorphic `Base*` inside a
   `SwigDirector_Derived` lives at +8 because Derived's vptr is at
   offset 0 but Base has no virtuals).  Standard SWIG targets
   (python, matlab) call cast->converter for the same reason; the
   wasm-js target skipped it pre-Phase-4.3 because no director paths
   exercised it.

   When `type` is null (the legacy generic to_ptr<M> fallback), accept
   any proxy carrying a `_ptr` -- preserves the dormant fallback path
   while real callers route through the typed path. */
SWIGRUNTIME int
SWIG_WASMJS_ConvertPtrAndOwn(EM_VAL obj, void **pptr, swig_type_info *type,
                             int SWIGUNUSEDPARM(flags), int *own) {
  if (!obj) return SWIG_ERROR;
  emscripten::val v = emscripten::val::take_ownership(obj);
  bool has_ptr = v.hasOwnProperty("_ptr");
  if (!has_ptr) {
    v.release_ownership();
    return SWIG_ERROR;
  }
  uintptr_t raw = v["_ptr"].as<uintptr_t>();
  void *p = reinterpret_cast<void*>(raw);
  /* A proxy after delete(): no object to convert */
  if (!p) {
    v.release_ownership();
    return SWIG_ERROR;
  }
  bool type_ok = true;
  if (type) {
    type_ok = false;
    /* `_swig_type` lives on the proxy prototype, not as an own
       property -- read through proto chain and check typeof. */
    emscripten::val tprop = v["_swig_type"];
    if (tprop.typeOf().as<std::string>() == "string") {
      std::string vtag = tprop.as<std::string>();
      if (vtag == type->name) {
        /* Direct match: requested type IS the proxy's type, no
           offset adjustment needed. */
        type_ok = true;
      } else {
        /* Cast required.  Walk `type->cast` looking for an entry whose
           `type->name` matches the proxy's tag.  When found, invoke
           the converter -- the C++ cast helper that applies inheritance
           offsets (e.g. `(Base*)(Derived*)x` for Derived->Base).

           Important: SWIG cast_info arrays are TERMINATED by a sentinel
           `{0, 0, 0, 0}` and entries are visited via POINTER ARITHMETIC
           (++cast), not the `next` linked-list pointer.  The `next`
           field is only populated by SWIG_InitializeModule, which we
           skip in the wasm-js runtime.  Without init, `next == NULL`
           on every entry -- so `cast = cast->next` would terminate
           after the first entry, missing all the casts we need. */
        swig_cast_info *cast = type->cast;
        while (cast && cast->type && cast->type->name) {
          if (vtag == cast->type->name) {
            type_ok = true;
            if (cast->converter) {
              int newmemory = 0;
              p = cast->converter(p, &newmemory);
            }
            break;
          }
          ++cast;
        }
      }
    }
  }
  v.release_ownership();
  if (!type_ok) return SWIG_ERROR;
  if (pptr) *pptr = p;
  if (own)  *own  = 0;
  return SWIG_OK;
}

/* self of a method: the proxy's pointer, cast from its class to the declaring one; 0 if unrelated */
SWIGRUNTIME void *
SWIG_WASMJS_CastSelf(void *raw, swig_type_info *from, swig_type_info *to) {
  if (!raw || !from) return 0;
  if (from == to || !to) return raw;
  for (swig_cast_info *cast = to->cast; cast && cast->type; ++cast) {
    if (cast->type == from) {
      int newmemory = 0;
      return cast->converter ? cast->converter(raw, &newmemory) : raw;
    }
  }
  return 0;
}

SWIGRUNTIME int
SWIG_WASMJS_ConvertPtr(EM_VAL obj, void **pptr, swig_type_info *type, int flags) {
  return SWIG_WASMJS_ConvertPtrAndOwn(obj, pptr, type, flags, 0);
}

/* Wrap a raw C++ pointer in a fully-typed JS proxy instance.
   When `type->clientdata` is non-null (set by SWIG_WASMJS_init_cast_chains
   to the JS class name, e.g. "Foo"), call back into JS via
   `M.__wrap_<JsName>(ptr, owns)` -- which does
   `new JsName(__PRIVATE_CTOR, ptr, owns)` -- to produce a real proxy
   with `_swig_type` on the prototype.  Mirrors matlabrun.swg::
   SWIG_Matlab_NewPointerObj's mexCallMATLAB("<Class>_construct",...)
   call.  Falls back to a bare `{_ptr}` carrier when clientdata is unset
   (untyped pointers, types without a registered class).

   The `owns` boolean (derived from SWIG_POINTER_OWN) tells the proxy
   whether JS is responsible for calling SWIG_<C>_delete on GC.  Value
   returns ("SwigValueWrapper<T>" path -- `new T(result)` heap-clones)
   pass SWIG_POINTER_OWN; pointer/ref returns that share C++-internal
   storage pass 0.  The proxy's PRIVATE_CTOR branch FR-registers only
   when owns=1.  Without this, owning proxies leaked (every
   `f.call()`, `opti.solve()`, `vertcat(...)` etc. orphaned its heap
   wrapper).  Mirrors python.cxx's SwigPyObject.own and matlab.cxx's
   SwigPtr.own. */
SWIGRUNTIME EM_VAL
SWIG_WASMJS_NewPointerObj(void *ptr, swig_type_info *type, int flags) {
  if (!ptr) return 0;
  if (type && type->clientdata) {
    const char *js_name = (const char *)type->clientdata;
    std::string attr = "__wrap_";
    attr += js_name;
    emscripten::val wrap = emscripten::val::module_property(attr.c_str());
    if (!wrap.isUndefined() && !wrap.isNull()) {
      int owns = (flags & SWIG_POINTER_OWN) ? 1 : 0;
      emscripten::val proxy = wrap(
        emscripten::val(reinterpret_cast<uintptr_t>(ptr)),
        emscripten::val(owns));
      return proxy.release_ownership();
    }
  }
  emscripten::val obj = emscripten::val::object();
  obj.set("_ptr", emscripten::val(reinterpret_cast<uintptr_t>(ptr)));
  return obj.release_ownership();
}

/* Embind translator: bridges JS-level objects to EM_VAL handles that
   raw EMSCRIPTEN_KEEPALIVE wrappers can consume.  Without going all-in
   on embind function() registration for every wrapped C++ function,
   we expose ONE translator pair that JS calls to convert a JS value
   <-> EM_VAL handle (the i32 index into Embind's value table).

   Usage from JS:
     const h = Module.__swig_take_handle(jsObj);
     Module._swig_foo(h);          // wasm receives the EM_VAL via i32
     // h is consumed by the wasm side (val::take_ownership decrefs on
     // scope exit), so JS must NOT decref / use h after the call.

   And the reverse for returns:
     const val = Module.__swig_release_handle(h);  // h came from wasm */
/* Embind's `function()` binding system doesn't know about EM_VAL --
   it's the value-table handle type embind uses internally and isn't
   registered as a wire type.  Pass the handle as `uintptr_t` instead;
   same i32 wire format, just a type embind already understands. */
SWIGINTERN uintptr_t swig_wasmjs_take_handle(emscripten::val v) {
  return reinterpret_cast<uintptr_t>(v.release_ownership());
}
SWIGINTERN emscripten::val swig_wasmjs_release_handle(uintptr_t e) {
  return emscripten::val::take_ownership(reinterpret_cast<EM_VAL>(e));
}
EMSCRIPTEN_BINDINGS(swig_wasmjs_runtime) {
  emscripten::function("__swig_take_handle",    &swig_wasmjs_take_handle);
  emscripten::function("__swig_release_handle", &swig_wasmjs_release_handle);
}

/* SWIG_ErrorType + SWIG_DirOutFail: dependencies of `%dirout_fail`, which
   the standard directorin/directorout typemap bodies expand to.
   Matches the body matlab/python use, just with our own DirectorTypeMismatchException
   declared in `Lib/javascript/wasm/director.swg`.  We define these in the runtime
   header (rather than %include-ing `<typemaps/swigtypemaps.swg>`) so the
   wasm-js target stays lean -- the standard SWIGTYPE directorin/out bodies
   in swigtypemaps.swg target generic mxArray/PyObject signatures and we'd
   have to override most of them anyway. */
SWIGRUNTIME const char* SWIG_ErrorType(int code) {
  switch (code) {
    case SWIG_MemoryError:      return "SWIG:MemoryError";
    case SWIG_IOError:          return "SWIG:IOError";
    case SWIG_RuntimeError:     return "SWIG:RuntimeError";
    case SWIG_IndexError:       return "SWIG:IndexError";
    case SWIG_TypeError:        return "SWIG:TypeError";
    case SWIG_DivisionByZero:   return "SWIG:DivisionByZero";
    case SWIG_OverflowError:    return "SWIG:OverflowError";
    case SWIG_SyntaxError:      return "SWIG:SyntaxError";
    case SWIG_ValueError:       return "SWIG:ValueError";
    case SWIG_SystemError:      return "SWIG:SystemError";
    case SWIG_AttributeError:   return "SWIG:AttributeError";
    case SWIG_NullReferenceError: return "SWIG:NullReferenceError";
    default:                    return "SWIG:UnknownError";
  }
}

#define SWIG_DirOutFail(code, msg) \
  Swig::DirectorTypeMismatchException::raise(SWIG_ErrorType(code), msg)

/* Forward decl: definition emitted by javascript_wasm.cxx::top() alongside
   the swig_js_classes[] table (needs swig_type_initial[] which lives
   in the wrappers section, declared later in the generated .cpp). */
SWIGRUNTIME swig_type_info* SWIG_WASMJS_LookupByJsName(const char* js_name);

/* Wrap a raw C++ pointer via M.__wrap_<js_name>(ptr).  Bypasses
   swig_type_info, so usable for vector types (XVector) whose
   pointer-to-vector is NOT registered in swig_type_initial[] (SWIG
   only adds pointer types referenced via $descriptor in a wrapper
   signature; std::vector<M>* is rarely such -- vectors flow as values
   from from_ptr<vec<M>> via this helper).  Mirrors the body of
   SWIG_WASMJS_NewPointerObj's clientdata branch. */
/* Caller always passes a heap-allocated `ptr` (the from_ptr<vec<M>>
   template uses `new std::vector<M>(*a)`), so owns=1 is hard-coded. */
/* Array.isArray: also an array of another realm (vm context, iframe, worker),
   unlike val::isArray (instanceof the module's Array) */
SWIGRUNTIME bool SWIG_WASMJS_IsArray(const emscripten::val& v) {
  return emscripten::val::global("Array").call<bool>("isArray", v);
}

SWIGRUNTIME EM_VAL SWIG_WASMJS_WrapByName(void *ptr, const char *js_name) {
  if (!ptr) return 0;
  if (js_name) {
    std::string attr = "__wrap_";
    attr += js_name;
    emscripten::val wrap = emscripten::val::module_property(attr.c_str());
    if (!wrap.isUndefined() && !wrap.isNull()) {
      emscripten::val proxy = wrap(
        emscripten::val(reinterpret_cast<uintptr_t>(ptr)),
        emscripten::val(1));
      return proxy.release_ownership();
    }
  }
  emscripten::val obj = emscripten::val::object();
  obj.set("_ptr", emscripten::val(reinterpret_cast<uintptr_t>(ptr)));
  return obj.release_ownership();
}

/* Stubs for SwigModule machinery referenced by swigrun.swg when
   SWIG_MODULE_CLIENTDATA_TYPE is defined. */
static swig_module_info swig_wasmjs_module = { 0, 0, 0, 0, 0, 0 };

SWIGRUNTIME swig_module_info *
SWIG_WASMJS_GetModule(void *SWIGUNUSEDPARM(clientdata)) {
  return &swig_wasmjs_module;
}

SWIGRUNTIME void
SWIG_WASMJS_SetModule(void *SWIGUNUSEDPARM(clientdata), swig_module_info *pointer) {
  swig_wasmjs_module = *pointer;
}

#define SWIG_GetModule(clientdata)            SWIG_WASMJS_GetModule(clientdata)
#define SWIG_SetModule(clientdata, pointer)   SWIG_WASMJS_SetModule(clientdata, pointer)
