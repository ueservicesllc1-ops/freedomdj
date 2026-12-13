add_executable(fdj_engine_test engine_test.cpp)
target_link_libraries(fdj_engine_test PRIVATE fdj_engine fdj_analysis)
enable_testing()
add_test(NAME engine COMMAND fdj_engine_test)
