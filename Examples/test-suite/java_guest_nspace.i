%module(directors="1") java_guest_nspace

// No factory methods for the classes in the package of a namespace

%include <javaguest.swg>

%nspace space::Point;

%inline %{
namespace space {
struct Point {
  int x;
  Point(int x) : x(x) {}
};
}
struct Global {
  int x;
  Global(int x) : x(x) {}
};
%}
