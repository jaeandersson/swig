classdef matlab_director_output_derived < matlab_director_output.B
  methods
    function self = matlab_director_output_derived()
      self@matlab_director_output.B();
    end
    function [r, o] = f(self)
      r = 5;
      o = 6;
    end
  end
end
