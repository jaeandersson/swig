%module(directors="1") java_guest_argout

// An argout typemap which does not set $result is not an output

%include <javaguest.swg>

%typemap(argout) Counter &counted "$1->n++;"

%inline %{
struct Counter {
  int n;
  Counter() : n(0) {}
};
void visit(Counter &counted) {}
int visit_value(Counter &counted) { return 5; }
%}
