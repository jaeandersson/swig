import java_guest_small_int.*;

public class java_guest_small_int_runme {
  static {
    try {
      System.loadLibrary("java_guest_small_int");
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
    check(java_guest_small_int.same_schar(-128).equals(-128L), "signed char");
    check(java_guest_small_int.same_uchar(255).equals(255L), "unsigned char");
    check(java_guest_small_int.same_short(-32768).equals(-32768L), "short");
    check(java_guest_small_int.same_ushort(65535).equals(65535L), "unsigned short");
    rejected(java_guest_small_int::same_schar, 128);
    rejected(java_guest_small_int::same_uchar, -1);
    rejected(java_guest_small_int::same_short, 100000);
    rejected(java_guest_small_int::same_ushort, 65536);
  }
}
