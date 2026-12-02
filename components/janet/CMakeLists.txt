idf_component_register(SRCS "janet.c" "port.c" INCLUDE_DIRS "." PRIV_REQUIRES heap log)
# Vendored generated code: do not fail the build on its warnings
target_compile_options(${COMPONENT_LIB} PRIVATE -w)
