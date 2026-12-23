import java_no_factory.*;

public class java_no_factory_runme {
  static {
    try {
      System.loadLibrary("java_no_factory");
    } catch (UnsatisfiedLinkError e) {
      System.err.println("Native code library failed to load. See the chapter on Dynamic Linking Problems in the SWIG Java documentation for help.\n" + e);
      System.exit(1);
    }
  }
  static void check(boolean ok, String what) {
    if (!ok) throw new RuntimeException("FAIL " + what);
  }
  public static void main(String[] argv) {
    check(new Item(3).getN() == 3, "constructor");
    for (java.lang.reflect.Method m : java_no_factory.class.getMethods())
      check(!m.getName().equals("Item"), "no factory: " + m);
  }
}
