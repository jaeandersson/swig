include(joinpath(@__DIR__, "julia_map_keys.jl"))
using .julia_map_keys

# swig -julia -c++ julia_map_keys.i; build libjulia_map_keys_wrap against julia.h
@assert sum_values(Dict("a" => 1, "b" => 2)) == 3
@assert sum_values(Dict(:a => 1, :b => 2)) == 3
@assert sum_values((a = 1, b = 2)) == 3
@assert key_list((b = 2, a = 1)) == "ab"
@assert sum_values(NamedTuple()) == 0
try
    sum_values(Dict(1 => 2))
    error("an Int key did not throw")
catch e
    @assert e isa julia_map_keys.SwigError
end
@assert null_object() === nothing
@assert same_object([1, 2]) == [1, 2]
println("julia_map_keys: ok")
