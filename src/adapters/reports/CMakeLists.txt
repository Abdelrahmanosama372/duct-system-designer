include("${CMAKE_CURRENT_SOURCE_DIR}/cmake/OpenXlsx.cmake")
function(dsd_add_report_export_sources target)
    target_sources(${target} PRIVATE
        "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/report_manager.cpp"
        "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/excel/workbook.cpp"
        "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/excel/excel_exporter.cpp"
        "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/excel/duct_weight_excel_writer.cpp"
        "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/excel/duct_fitting_weight_excel_writer.cpp"
        "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/excel/pressure_loss_report_1_excel_writer.cpp"
        "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/excel/pressure_loss_report_2_excel_writer.cpp")
    target_include_directories(${target} PRIVATE "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/include")
    target_link_libraries(${target} PRIVATE OpenXLSX::OpenXLSX)
    # OpenXLSX's XML backend stays confined to this adapter.
    if(TARGET pugixml::static)
        target_link_libraries(${target} PRIVATE pugixml::static)
    elseif(TARGET pugixml::pugixml)
        target_link_libraries(${target} PRIVATE pugixml::pugixml)
    endif()
endfunction()
