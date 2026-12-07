# Writes SolsticeCommit.h with the seven-character Git commit of SOURCE_DIR. Without Git or a checkout, the commit is
# empty. The file changes only when its text changes.
execute_process(
    COMMAND git rev-parse --short=7 HEAD
    WORKING_DIRECTORY "${SOURCE_DIR}"
    OUTPUT_VARIABLE commit
    OUTPUT_STRIP_TRAILING_WHITESPACE
    ERROR_QUIET
    RESULT_VARIABLE result)
if (NOT result EQUAL 0)
    set(commit "")
endif()

set(content "#pragma once\n\nnamespace solstice\n{\n// The seven-character Git commit of the build. It is empty when the build has no Git commit.\ninline constexpr char buildCommit[] = \"${commit}\";\n}\n")
set(existing "")
if (EXISTS "${OUTPUT}")
    file(READ "${OUTPUT}" existing)
endif()
if (NOT existing STREQUAL content)
    file(WRITE "${OUTPUT}" "${content}")
endif()
