import java_guest_int_range.*;

public class java_guest_int_range_runme {
  static {
    try {
      System.loadLibrary("java_guest_int_range");
    } catch (UnsatisfiedLinkError e) {
      System.err.println("Native code library failed to load. See the chapter on Dynamic Linking Problems in the SWIG Java documentation for help.\n" + e);
      System.exit(1);
    }
  }
  static void check(boolean ok, String what) {
    if (!ok) throw new RuntimeException("FAIL " + what);
  }
  static void rejected(java.util.function.Function<Object, Object> f, Object x) {
    Object r;
    try {
      r = f.apply(x);
    } catch (RuntimeException e) {
      return;
    }
    throw new RuntimeException("FAIL " + x + " became " + r);
  }
  public static void main(String[] argv) {
    check(java_guest_int_range.same_int(-7L).equals(-7L), "int");
    check(java_guest_int_range.same_unsigned(4000000000L).equals(4000000000L), "unsigned int");
    check(java_guest_int_range.same_unsigned64(-1L).equals(-1L), "unsigned long long keeps its bits");
    rejected(java_guest_int_range::same_int, 1L << 40);
    rejected(java_guest_int_range::same_unsigned, -1);
  }
}
