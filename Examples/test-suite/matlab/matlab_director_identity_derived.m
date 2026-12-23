classdef matlab_director_identity_derived < matlab_director_identity.B
  methods
    function self = matlab_director_identity_derived()
      self@matlab_director_identity.B();
    end
    function r = id(self)
      r = int32(42);
    end
  end
end
