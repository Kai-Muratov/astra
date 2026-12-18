# Run in script mode after linking astra.exe. This intentionally inspects PE
# imports instead of assuming a fixed list of MinGW runtime libraries.

if(NOT DEFINED ASTRA_EXECUTABLE OR NOT EXISTS "${ASTRA_EXECUTABLE}")
    message(FATAL_ERROR "ASTRA_EXECUTABLE must name the linked PE executable")
endif()
if(NOT DEFINED ASTRA_OUTPUT_DIR)
    get_filename_component(ASTRA_OUTPUT_DIR "${ASTRA_EXECUTABLE}" DIRECTORY)
endif()
if(NOT DEFINED ASTRA_REPORT)
    set(ASTRA_REPORT "${ASTRA_OUTPUT_DIR}/runtime-dependencies.txt")
endif()
if(NOT DEFINED ASTRA_OBJDUMP OR ASTRA_OBJDUMP STREQUAL "" OR
   ASTRA_OBJDUMP MATCHES "-NOTFOUND$")
    message(WARNING "No objdump/llvm-objdump was supplied; runtime DLL scan was not run")
    return()
endif()

set(ASTRA_COMPILERS "")
foreach(compiler IN ITEMS "${ASTRA_C_COMPILER}" "${ASTRA_CXX_COMPILER}")
    if(compiler AND EXISTS "${compiler}")
        list(APPEND ASTRA_COMPILERS "${compiler}")
    endif()
endforeach()

set(ASTRA_SEARCH_PATHS "${ASTRA_RUNTIME_SEARCH_PATHS}")
foreach(compiler IN LISTS ASTRA_COMPILERS)
    get_filename_component(compiler_dir "${compiler}" DIRECTORY)
    get_filename_component(compiler_root "${compiler_dir}/.." ABSOLUTE)
    list(APPEND ASTRA_SEARCH_PATHS
        "${compiler_dir}"
        "${compiler_root}/bin"
        "${compiler_root}/lib"
        "${compiler_root}/x86_64-w64-mingw32/bin"
        "${compiler_root}/x86_64-w64-mingw32/lib"
        "${compiler_dir}/../x86_64-w64-mingw32/bin"
        "${compiler_dir}/../x86_64-w64-mingw32/lib"
    )
endforeach()
# Prefer the selected toolchain over stale files from an earlier build. The
# output directory is a fallback so an incremental relink can reuse DLLs that
# were deployed previously.
list(APPEND ASTRA_SEARCH_PATHS "${ASTRA_OUTPUT_DIR}")
list(REMOVE_DUPLICATES ASTRA_SEARCH_PATHS)

# These are supplied by Windows or by its UCRT/API-set loader. MSVC redist
# DLLs are deliberately NOT allowlisted: they must be found and reported too.
set(ASTRA_SYSTEM_DLLS
    advapi32.dll avrt.dll bcrypt.dll comctl32.dll comdlg32.dll credui.dll
    d3d11.dll d3dcompiler_47.dll dwmapi.dll dxgi.dll fltlib.dll gdi32.dll
    gdi32full.dll hid.dll imm32.dll iphlpapi.dll kernel32.dll kernelbase.dll
    mmdevapi.dll msvcrt.dll normaliz.dll ntdll.dll ole32.dll oleaut32.dll
    psapi.dll rpcrt4.dll setupapi.dll shell32.dll user32.dll userenv.dll
    ucrtbase.dll version.dll winhttp.dll winmm.dll wldap32.dll ws2_32.dll
    xinput1_3.dll xinput1_4.dll xinput9_1_0.dll
)

function(astra_is_system_dll dll result)
    string(TOLOWER "${dll}" lower)
    set(is_system FALSE)
    if(lower MATCHES "^(api|ext)-ms-win-")
        set(is_system TRUE)
    else()
        list(FIND ASTRA_SYSTEM_DLLS "${lower}" index)
        if(NOT index EQUAL -1)
            set(is_system TRUE)
        endif()
    endif()
    set(${result} "${is_system}" PARENT_SCOPE)
endfunction()

function(astra_read_imports file output)
    execute_process(
        COMMAND "${ASTRA_OBJDUMP}" -p "${file}"
        RESULT_VARIABLE result
        OUTPUT_VARIABLE text
        ERROR_VARIABLE error
    )
    if(NOT result EQUAL 0)
        set(${output} "" PARENT_SCOPE)
        set(${output}_STATUS FALSE PARENT_SCOPE)
        set(${output}_ERROR "${error}" PARENT_SCOPE)
        return()
    endif()
    string(REGEX MATCHALL "DLL Name:[^\r\n]+" lines "${text}")
    if(NOT lines)
        set(${output} "" PARENT_SCOPE)
        set(${output}_STATUS FALSE PARENT_SCOPE)
        set(${output}_ERROR "No PE DLL imports found in objdump output" PARENT_SCOPE)
        return()
    endif()
    set(imports "")
    foreach(line IN LISTS lines)
        string(REGEX REPLACE "^.*DLL Name:[ \t]*" "" dll "${line}")
        string(STRIP "${dll}" dll)
        if(dll)
            list(APPEND imports "${dll}")
        endif()
    endforeach()
    list(REMOVE_DUPLICATES imports)
    set(${output} "${imports}" PARENT_SCOPE)
    set(${output}_STATUS TRUE PARENT_SCOPE)
    set(${output}_ERROR "" PARENT_SCOPE)
endfunction()

function(astra_find_runtime_dll dll result)
    set(found "")
    foreach(directory IN LISTS ASTRA_SEARCH_PATHS)
        if(NOT directory OR NOT IS_DIRECTORY "${directory}")
            continue()
        endif()
        if(EXISTS "${directory}/${dll}")
            set(found "${directory}/${dll}")
            break()
        endif()
        # PE imports are case-insensitive on Windows, while a cross-host
        # filesystem may be case-sensitive. Match directory entries too.
        file(GLOB entries LIST_DIRECTORIES false "${directory}/*")
        foreach(entry IN LISTS entries)
            get_filename_component(entry_name "${entry}" NAME)
            string(TOLOWER "${entry_name}" entry_lower)
            string(TOLOWER "${dll}" dll_lower)
            if(entry_lower STREQUAL dll_lower)
                set(found "${entry}")
                break()
            endif()
        endforeach()
        if(found)
            break()
        endif()
    endforeach()

    # GCC can identify its own runtime even when it is outside the standard
    # search directories. Zig/Clang simply return no useful path here.
    if(NOT found)
        foreach(compiler IN LISTS ASTRA_COMPILERS)
            execute_process(
                COMMAND "${compiler}" "-print-file-name=${dll}"
                RESULT_VARIABLE query_result
                OUTPUT_VARIABLE query_output
                ERROR_QUIET
                OUTPUT_STRIP_TRAILING_WHITESPACE
            )
            if(query_result EQUAL 0 AND query_output AND EXISTS "${query_output}")
                set(found "${query_output}")
                break()
            endif()
        endforeach()
    endif()
    set(${result} "${found}" PARENT_SCOPE)
endfunction()

astra_read_imports("${ASTRA_EXECUTABLE}" pending)
if(NOT pending_STATUS)
    message(FATAL_ERROR "Could not inspect ${ASTRA_EXECUTABLE}: ${pending_ERROR}")
endif()

set(queue "${pending}")
set(processed "")
set(system_imports "")
set(deployed "")
set(missing "")
set(scan_errors "")
while(queue)
    list(GET queue 0 dll)
    list(REMOVE_AT queue 0)
    string(TOLOWER "${dll}" key)
    list(FIND processed "${key}" already_processed)
    if(NOT already_processed EQUAL -1)
        continue()
    endif()
    list(APPEND processed "${key}")

    astra_is_system_dll("${dll}" is_system)
    if(is_system)
        list(APPEND system_imports "${dll}")
        continue()
    endif()

    astra_find_runtime_dll("${dll}" source)
    if(NOT source)
        list(APPEND missing "${dll}")
        continue()
    endif()

    get_filename_component(dll_name "${source}" NAME)
    set(destination "${ASTRA_OUTPUT_DIR}/${dll_name}")
    get_filename_component(source_absolute "${source}" ABSOLUTE)
    get_filename_component(destination_absolute "${destination}" ABSOLUTE)
    if(NOT source_absolute STREQUAL destination_absolute)
        execute_process(
            COMMAND "${CMAKE_COMMAND}" -E copy_if_different
                "${source_absolute}" "${destination_absolute}"
            RESULT_VARIABLE copy_result
            ERROR_VARIABLE copy_error
        )
        if(NOT copy_result EQUAL 0)
            list(APPEND scan_errors "${dll_name}: ${copy_error}")
            continue()
        endif()
    endif()
    list(APPEND deployed "${dll_name} <- ${source_absolute}")

    # Runtime DLLs can have their own non-system imports. Scan the deployed
    # file and append those imports to the same work queue.
    astra_read_imports("${destination_absolute}" nested)
    if(nested_STATUS)
        list(APPEND queue ${nested})
    else()
        list(APPEND scan_errors "${dll_name}: ${nested_ERROR}")
    endif()
endwhile()

set(deployment_status "OK")
if(missing OR scan_errors)
    set(deployment_status "INCOMPLETE")
endif()
set(report_lines
    "Astra Windows runtime dependency report"
    "Executable: ${ASTRA_EXECUTABLE}"
    "Inspector: ${ASTRA_OBJDUMP}"
    "Status: ${deployment_status}"
    ""
    "System imports (not copied):"
)
foreach(dll IN LISTS system_imports)
    list(APPEND report_lines "  ${dll}")
endforeach()
list(APPEND report_lines "" "Deployed non-system imports (recursively scanned):")
foreach(entry IN LISTS deployed)
    list(APPEND report_lines "  ${entry}")
endforeach()
if(missing)
    list(APPEND report_lines "" "Missing non-system imports:")
    foreach(dll IN LISTS missing)
        list(APPEND report_lines "  ${dll}")
        message(WARNING
            "Astra cannot find required runtime DLL '${dll}'. Direct launching may fail. "
            "Add the matching compiler runtime directory to ASTRA_RUNTIME_SEARCH_PATHS "
            "or rebuild with the complete MinGW toolchain.")
    endforeach()
endif()
if(scan_errors)
    list(APPEND report_lines "" "Scan/copy errors:")
    foreach(entry IN LISTS scan_errors)
        list(APPEND report_lines "  ${entry}")
        message(WARNING "Astra runtime dependency scan: ${entry}")
    endforeach()
endif()
if(NOT missing AND NOT scan_errors)
    list(APPEND report_lines "" "All discovered non-system imports were deployed.")
    message(STATUS "Astra runtime DLL scan passed; report: ${ASTRA_REPORT}")
else()
    list(APPEND report_lines "" "Deployment is INCOMPLETE - see warnings above.")
endif()
string(REPLACE ";" "\n" report_text "${report_lines}")
file(WRITE "${ASTRA_REPORT}" "${report_text}\n")
