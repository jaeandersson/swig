classdef matlab_abstract_derived < matlab_abstract.Base
  methods
    function self = matlab_abstract_derived()
      self@matlab_abstract.Base();
    end
    function r = id(self)
      r = int32(42);
    end
  end
end
