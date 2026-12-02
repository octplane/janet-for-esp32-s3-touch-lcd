# WHOLE_ARCHIVE: apps register themselves through static constructors that nothing else references
idf_component_register(SRCS "main.cpp" "hello_app.cpp" INCLUDE_DIRS "." WHOLE_ARCHIVE)
target_compile_options(${COMPONENT_LIB} PRIVATE -Wno-missing-field-initializers)
