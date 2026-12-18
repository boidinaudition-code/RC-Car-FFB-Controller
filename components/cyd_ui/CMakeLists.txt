idf_component_register(
    SRCS "src/canvas.cpp" "src/pages.cpp" "src/render.cpp"
    INCLUDE_DIRS "include" "../contracts/include" "../wire/include")
target_compile_features(${COMPONENT_LIB} PUBLIC cxx_std_17)
target_compile_options(${COMPONENT_LIB} PRIVATE -Wall -Wextra -Werror -pedantic)
