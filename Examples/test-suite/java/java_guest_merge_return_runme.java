import java_guest_merge_return.*;

public class java_guest_merge_return_runme {
  static {
    try {
      System.loadLibrary("java_guest_merge_return");
    } catch (UnsatisfiedLinkError e) {
      System.err.println("Native code library failed to load. See the chapter on Dynamic Linking Problems in the SWIG Java documentation for help.\n" + e);
      System.exit(1);
    }
  }
  static void check(boolean ok, String what) {
    if (!ok) throw new RuntimeException("FAIL " + what);
  }
  public static void main(String[] argv) {
    check(java_guest_merge_return.pick(java.util.List.of(new First())).id() == 1, "first overload");
  }
}
