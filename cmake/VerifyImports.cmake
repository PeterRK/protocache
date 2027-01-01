file(MAKE_DIRECTORY "${OUTPUT_DIR}")
file(WRITE "${OUTPUT_DIR}/dep.proto" [=[
    syntax = "proto3";
    package dep;
    option java_package = "dep";
    option csharp_namespace = "Dep";
    message Node { Node next = 1; }
    message Bad { repeated int32 _x_ = 2; }
    message Wrapper { map<string, Bad> items = 1; }
    message Flags { map<bool, int32> values = 1; }
]=])

function(check_import generator plugin output field reason)
    file(WRITE "${OUTPUT_DIR}/root.proto" "
        syntax = \"proto3\";
        import \"dep.proto\";
        option java_package = \"example\";
        option csharp_namespace = \"Example\";
        message Root { ${field} }
    ")
    execute_process(
        COMMAND "${PROTOC_EXECUTABLE}" "-I${OUTPUT_DIR}"
            "--plugin=protoc-gen-${generator}=${plugin}" "--${generator}_out=${OUTPUT_DIR}" root.proto
        RESULT_VARIABLE result
        ERROR_VARIABLE error
    )
    if(reason STREQUAL "")
        if(NOT result EQUAL 0)
            message(FATAL_ERROR "${generator} rejected ${field}\n${error}")
        endif()
        file(READ "${OUTPUT_DIR}/${output}" content)
        if(NOT content MATCHES "ObjectArray<.*Node>")
            message(FATAL_ERROR "Unexpected alias type in ${output}")
        endif()
    elseif(result EQUAL 0 OR NOT error MATCHES "${reason}")
        message(FATAL_ERROR "${generator} expected '${reason}' for ${field}\n${error}")
    endif()
endfunction()

function(check_generator generator plugin output)
    set(args "${generator}" "${plugin}" "${output}")
    # A valid cycle must not pull in unrelated invalid declarations.
    check_import(${args} "repeated dep.Node _x_ = 1;" "")
    check_import(${args} "dep.Wrapper data = 1;" "container alias must be repeated and numbered 1")
    check_import(${args} "dep.Flags flags = 1;" "unsupported map key type")
    check_import(${args} "dep.Node node = 1; int32 _x_ = 2;" "reserved alias field")
endfunction()

check_generator(pcjv "${JAVA_PLUGIN}" "example/Root.java")
check_generator(pc.net "${CSHARP_PLUGIN}" "Root.pc.cs")
