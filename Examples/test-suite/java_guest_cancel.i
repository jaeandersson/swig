%module(directors="1") java_guest_cancel

// $message in %feature("director:cancel")

%{
#include <stdexcept>
#include <string>
%}

%include <javaguest.swg>

%feature("director") Handler;
%feature("director:cancel") Handler::compute "throw std::runtime_error(std::string(\"[\") + $message + \"]\");";

%inline %{
struct Handler {
  virtual ~Handler() {}
  virtual int compute() { return 0; }
};
int call(Handler &h) { return h.compute(); }
%}
