try
  matlab_throw_string.bad();
catch e
  assert(contains(e.message, 'the reason'))
  return
end
error('no exception')
