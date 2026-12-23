assert(matlab_string_null.len(['a' char(0) 'b']) == 3)
assert(matlab_string_null.len(['a' char([0 0])]) == 3)
assert(matlab_string_null.len('') == 0)
assert(isequal(matlab_string_null.same(['a' char(0) 'b']), ['a' char(0) 'b']))
