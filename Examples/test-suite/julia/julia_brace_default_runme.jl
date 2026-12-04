include(joinpath(@__DIR__, "julia_brace_default.jl"))
using .julia_brace_default

# swig -julia -c++ julia_brace_default.i; build libjulia_brace_default_wrap against julia.h
@assert n_values() == 0
@assert n_values([1.0, 2.0]) == 2
@assert add_n(1) == 4
@assert add_n(1, Settings()) == 4
println("julia_brace_default: ok")
