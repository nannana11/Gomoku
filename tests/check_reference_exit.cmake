execute_process(COMMAND "${CHECKER}" "${MODEL}" "${REFERENCE}"
    RESULT_VARIABLE outcome
    OUTPUT_VARIABLE output
    ERROR_VARIABLE errors
)
if(NOT outcome STREQUAL "1")
    message(FATAL_ERROR "Expected a numerical mismatch (exit 1), got ${outcome}.\n${output}\n${errors}")
endif()
