get_filename_component(OUTPUT_DIRECTORY "${OUTPUT}" DIRECTORY)
file(MAKE_DIRECTORY "${OUTPUT_DIRECTORY}")
execute_process(COMMAND "${GENERATOR}" --raw --name=gdigi_icon "${INPUT}"
    OUTPUT_FILE "${OUTPUT}" RESULT_VARIABLE RESULT)
if(NOT RESULT EQUAL 0)
    message(FATAL_ERROR "Unable to generate gdigi icon")
endif()
