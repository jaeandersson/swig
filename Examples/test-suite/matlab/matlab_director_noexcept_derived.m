classdef matlab_director_noexcept_derived < matlab_director_noexcept.B
  methods
    function self = matlab_director_noexcept_derived()
      self@matlab_director_noexcept.B();
    end
    function r = id(self)
      r = int32(42);
    end
  end
end
