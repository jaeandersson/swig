classdef matlab_director_direct_derived < matlab_director_direct.B
  methods
    function self = matlab_director_direct_derived()
      self@matlab_director_direct.B();
    end
    function r = id(self)
      r = int32(42);
    end
  end
end
