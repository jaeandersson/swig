import java_guest_merge_throws.*;

public class java_guest_merge_throws_runme {
  static {
    try {
      System.loadLibrary("java_guest_merge_throws");
    } catch (UnsatisfiedLinkError e) {
      System.err.println("Native code library failed to load. See the chapter on Dynamic Linking Problems in the SWIG Java documentation for help.\n" + e);
      System.exit(1);
    }
  }
  static void check(boolean ok, String what) {
    if (!ok) throw new RuntimeException("FAIL " + what);
  }
  public static void main(String[] argv) throws java.io.IOException {
    java.util.List<First> first = java.util.List.of(new First());
    java.util.List<Second> second = java.util.List.of(new Second());
    check(java_guest_merge_throws.run(first) == 1, "overload which does not throw");
    check(java_guest_merge_throws.Runner(first).getId() == 1, "factory of a merged constructor");
    try {
      java_guest_merge_throws.run(second);
      check(false, "run throws");
    } catch (java.io.IOException e) {
      check(e.getMessage().equals("failure"), "message: " + e);
    }
    try {
      new Runner(second);
      check(false, "constructor throws");
    } catch (java.io.IOException e) {
      check(e.getMessage().equals("failure"), "message: " + e);
    }
  }
}
