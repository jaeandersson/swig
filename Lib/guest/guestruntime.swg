%insert(runtime) %{
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include <stdio.h>
#include <limits.h>
#include <string>
#include <vector>
%}

%insert(runtime) "swigrun.swg";
%insert(runtime) "swigerrors.swg";
%insert(runtime) "guest/guestrun.swg";

%insert(initbeforefunc) "swiginit.swg"
%insert(initbeforefunc) "guest/guestapi.swg"
