foreach(required_variable IN ITEMS
    PROTOC_EXECUTABLE
    PLUGIN_EXECUTABLE
    GENERATOR_NAME
    PROTO_INCLUDE
    PROTO_FILE
    OUTPUT_DIR
    GENERATED_FILE_1
    EXPECTED_FILE_1
)
    if(NOT DEFINED ${required_variable} OR "${${required_variable}}" STREQUAL "")
        message(FATAL_ERROR "${required_variable} is required")
    endif()
endforeach()

file(REMOVE_RECURSE "${OUTPUT_DIR}")
file(MAKE_DIRECTORY "${OUTPUT_DIR}")

set(generator_command
    "${PROTOC_EXECUTABLE}"
    "-I${PROTO_INCLUDE}"
    "--plugin=protoc-gen-${GENERATOR_NAME}=${PLUGIN_EXECUTABLE}"
)
if(DEFINED GENERATOR_OPTION AND NOT "${GENERATOR_OPTION}" STREQUAL "")
    list(APPEND generator_command "--${GENERATOR_NAME}_opt=${GENERATOR_OPTION}")
endif()
list(APPEND generator_command "--${GENERATOR_NAME}_out=${OUTPUT_DIR}")

execute_process(
    COMMAND ${generator_command} "${PROTO_FILE}"
    RESULT_VARIABLE generator_result
    OUTPUT_VARIABLE generator_stdout
    ERROR_VARIABLE generator_stderr
)
if(NOT generator_result EQUAL 0)
    message(FATAL_ERROR
        "protoc-gen-${GENERATOR_NAME} failed with ${generator_result}\n"
        "stdout:\n${generator_stdout}\n"
        "stderr:\n${generator_stderr}"
    )
endif()

foreach(index RANGE 1 2)
    if(DEFINED GENERATED_FILE_${index} OR DEFINED EXPECTED_FILE_${index})
        if(NOT DEFINED GENERATED_FILE_${index} OR NOT DEFINED EXPECTED_FILE_${index})
            message(FATAL_ERROR "generated/expected file ${index} must be specified together")
        endif()
        set(generated_path "${OUTPUT_DIR}/${GENERATED_FILE_${index}}")
        set(expected_path "${EXPECTED_FILE_${index}}")
        if(NOT EXISTS "${generated_path}")
            message(FATAL_ERROR "generator did not create ${generated_path}")
        endif()

        file(READ "${generated_path}" generated_content)
        file(READ "${expected_path}" expected_content)
        string(REPLACE "\r\n" "\n" generated_content "${generated_content}")
        string(REPLACE "\r\n" "\n" expected_content "${expected_content}")
        if(NOT generated_content STREQUAL expected_content)
            message(FATAL_ERROR
                "${generated_path} differs from ${expected_path}; regenerate the fixture"
            )
        endif()
    endif()
endforeach()

function(expect_rejected_schema source reason)
    set(path "${OUTPUT_DIR}/invalid.proto")
    file(WRITE "${path}" "${source}\n")
    execute_process(
        COMMAND ${generator_command} "-I${OUTPUT_DIR}" "${path}"
        RESULT_VARIABLE result
        ERROR_VARIABLE error
    )
    if(result EQUAL 0 OR NOT error MATCHES "${reason}")
        message(FATAL_ERROR "Expected '${reason}' for ${source}\n${error}")
    endif()
endfunction()

expect_rejected_schema("syntax = \"proto2\"; message M { optional int32 x = 1; }" "requires proto3")
expect_rejected_schema("syntax = \"proto3\"; message M {}" "no active fields")
expect_rejected_schema("syntax = \"proto3\"; message M { int32 x = 1 [deprecated = true]; }" "no active fields")
expect_rejected_schema("syntax = \"proto3\"; message M { int32 x = 8; }" "too sparse")
expect_rejected_schema("syntax = \"proto3\"; message Old { option deprecated = true; }
    message M { map<int32, Old> x = 1; }" "unavailable type")

if(GENERATOR_NAME STREQUAL "pcpy")
    expect_rejected_schema([=[syntax = "proto3";
        message A { enum Status { OPEN = 0; } Status status = 1; }
        message B { enum Status { PAID = 0; } Status status = 1; }]=]
        "duplicate Python name Status")

    file(WRITE "${OUTPUT_DIR}/leaf.proto" [=[syntax = "proto3";
        message Leaf { int32 value = 1; }]=])
    file(WRITE "${OUTPUT_DIR}/bridge.proto" [=[syntax = "proto3";
        import public "leaf.proto"; message Bridge { Leaf leaf = 1; }]=])
    file(WRITE "${OUTPUT_DIR}/root.proto" [=[syntax = "proto3";
        import "bridge.proto"; message Root { Leaf leaf = 1; }]=])
    execute_process(
        COMMAND ${generator_command} "-I${OUTPUT_DIR}" "${OUTPUT_DIR}/root.proto"
        RESULT_VARIABLE result
        ERROR_VARIABLE error
    )
    if(NOT result EQUAL 0)
        message(FATAL_ERROR "Failed to resolve public import: ${error}")
    endif()
    file(READ "${OUTPUT_DIR}/root_pc.py" content)
    if(NOT content MATCHES "import leaf_pc " OR content MATCHES "import bridge_pc ")
        message(FATAL_ERROR "Expected only the referenced dependency in root_pc.py")
    endif()
endif()
