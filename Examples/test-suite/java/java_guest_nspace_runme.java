import java_guest_nspacePackage.*;

public class java_guest_nspace_runme {
  static {
    try {
      System.loadLibrary("java_guest_nspace");
    } catch (UnsatisfiedLinkError e) {
      System.err.println("Native code library failed to load. See the chapter on Dynamic Linking Problems in the SWIG Java documentation for help.\n" + e);
      System.exit(1);
    }
  }
  static void check(boolean ok, String what) {
    if (!ok) throw new RuntimeException("FAIL " + what);
  }
  public static void main(String[] argv) {
    check(new java_guest_nspacePackage.space.Point(3).getX() == 3, "class in a namespace");
    check(java_guest_nspace.Global(4).getX() == 4, "factory of a class in the module package");
  }
}
