import java_guest_argout.*;

public class java_guest_argout_runme {
  static {
    try {
      System.loadLibrary("java_guest_argout");
    } catch (UnsatisfiedLinkError e) {
      System.err.println("Native code library failed to load. See the chapter on Dynamic Linking Problems in the SWIG Java documentation for help.\n" + e);
      System.exit(1);
    }
  }
  static void check(boolean ok, String what) {
    if (!ok) throw new RuntimeException("FAIL " + what);
  }
  public static void main(String[] argv) throws Exception {
    Counter c = new Counter();
    java_guest_argout.visit(c);
    check(java_guest_argout.visit_value(c) == 5 && c.getN() == 2, "argout typemaps ran");
    check(java_guest_argout.class.getMethod("visit", Counter.class).getReturnType() == void.class, "visit returns void");
  }
}
