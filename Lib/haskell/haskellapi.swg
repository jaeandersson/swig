/* -----------------------------------------------------------------------------
 * haskellapi.swg
 *
 * Calls from Haskell: the error of a failed call returns with it, since GHC may
 * run the next foreign call of a Haskell thread on another OS thread.
 * ----------------------------------------------------------------------------- */

extern "C" {
typedef int (*swig_hs_entry_t)(int resc, SwigRV **resv, int argc, SwigRV **argv);

/* 0, or the error code with the message in *err */
SWIGEXPORT int swig_hs_invoke(swig_hs_entry_t f, int resc, SwigRV **resv, int argc, SwigRV **argv, SwigRV **err) {
  swig_rv_clear_error();
  *err = 0;
  if (f(resc, resv, argc, argv) == 0) return 0;
  int code = SWIG_lasterror_code ? SWIG_lasterror_code : SWIG_UnknownError;
  const char *msg = SWIG_lasterror_msg ? SWIG_lasterror_msg : "";
  *err = SWIG_Guest_NewStr(msg, strlen(msg));
  swig_rv_clear_error();
  return code;
}
}
