import java_guest_cancel.*;

public class java_guest_cancel_runme {
  static {
    try {
      System.loadLibrary("java_guest_cancel");
    } catch (UnsatisfiedLinkError e) {
      System.err.println("Native code library failed to load. See the chapter on Dynamic Linking Problems in the SWIG Java documentation for help.\n" + e);
      System.exit(1);
    }
  }
  static void check(boolean ok, String what) {
    if (!ok) throw new RuntimeException("FAIL " + what);
  }
  static String message(RuntimeException thrown) {
    Handler h = new Handler() {
      @Override public int compute() { throw thrown; }
    };
    try {
      java_guest_cancel.call(h);
    } catch (RuntimeException e) {
      return e.getMessage();
    }
    return "nothing thrown";
  }
  public static void main(String[] argv) {
    String m = message(new java.util.concurrent.CancellationException("stop"));
    check(m.equals("[stop]"), "message of the cancellation: " + m);
    m = message(new IllegalStateException("other"));
    check(m.contains("compute() threw java.lang.IllegalStateException") && m.contains("other"), "message of another exception: " + m);
  }
}
