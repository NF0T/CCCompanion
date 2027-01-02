# cc_add_test(<name> <sources...>): one Qt Test executable, registered with ctest.
function(cc_add_test name)
    add_executable(${name} ${ARGN})
    target_link_libraries(${name} PRIVATE cccompanion-lib Qt6::Test)
    add_test(NAME ${name} COMMAND ${name})
endfunction()

cc_add_test(test_mainwindow test_mainwindow.cpp)
cc_add_test(test_database test_database.cpp)
cc_add_test(test_contactstore test_contactstore.cpp)
cc_add_test(test_paradoxtable test_paradoxtable.cpp)
cc_add_test(test_ccloggerimport test_ccloggerimport.cpp)
