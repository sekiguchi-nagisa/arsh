#===================#
#    irx host       #
#===================#

# Protocol host which lets the irx regex fuzzer drive the arsh regex engine. It is a normal
# program of this build (it links the same `regex` library as the `Regex` builtin), so the
# engine it tests is the one that ships.
#
#   build/irx/arsh_host [interp|span|capture|...]
#
# See tools/irx/README.md for how to hand it to irx and for the target definition.

add_executable(arsh_host arsh_host.cpp)
target_link_libraries(arsh_host regex)
