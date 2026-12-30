idf_component_register(SRCS "codec.cpp" INCLUDE_DIRS "include" "../contracts/include")
target_compile_features(${COMPONENT_LIB} PUBLIC cxx_std_17)
target_compile_options(${COMPONENT_LIB} PRIVATE -Wall -Wextra -Werror -pedantic)
