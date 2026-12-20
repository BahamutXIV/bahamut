# Generates version.cpp through Git itself, including a full commit identity
# in describe output. configure_file preserves an unchanged output's timestamp.
# Docker requires clean, resolvable metadata; other source distributions retain
# the optional "unknown" fallback.

find_program(GIT_EXECUTABLE git)

# Docker mounts the metadata outside the source tree and names it through
# BAHAMUT_GIT_*. The plain GIT_* names apply to these three commands only:
# exported process-wide they reach FetchContent's git clone, which refuses a
# clone into a repository whose work tree already exists.
set(bahamutGitEnvironment "")
foreach(variable GIT_DIR GIT_COMMON_DIR GIT_WORK_TREE)
    if(NOT "$ENV{BAHAMUT_${variable}}" STREQUAL "")
        list(APPEND bahamutGitEnvironment "${variable}=$ENV{BAHAMUT_${variable}}")
    endif()
endforeach()
set(bahamutGit "${GIT_EXECUTABLE}" -c "safe.directory=${BAHAMUT_SOURCE_DIR}")
if(bahamutGitEnvironment)
    set(bahamutGit "${CMAKE_COMMAND}" -E env ${bahamutGitEnvironment} ${bahamutGit})
endif()

set(bahamutGitDescribe "")
set(bahamutGitBranch "")
set(bahamutGitCommitDate "")
if(GIT_EXECUTABLE)
    execute_process(
        COMMAND ${bahamutGit}
            describe --always --long --abbrev=40 --dirty
        WORKING_DIRECTORY "${BAHAMUT_SOURCE_DIR}"
        RESULT_VARIABLE bahamutGitDescribeResult
        OUTPUT_VARIABLE bahamutGitDescribe
        ERROR_QUIET
        OUTPUT_STRIP_TRAILING_WHITESPACE
    )
    execute_process(
        COMMAND ${bahamutGit}
            rev-parse --abbrev-ref HEAD
        WORKING_DIRECTORY "${BAHAMUT_SOURCE_DIR}"
        RESULT_VARIABLE bahamutGitBranchResult
        OUTPUT_VARIABLE bahamutGitBranch
        ERROR_QUIET
        OUTPUT_STRIP_TRAILING_WHITESPACE
    )
    execute_process(
        COMMAND ${bahamutGit}
            log -1 --format=%cd --date=local
        WORKING_DIRECTORY "${BAHAMUT_SOURCE_DIR}"
        RESULT_VARIABLE bahamutGitCommitDateResult
        OUTPUT_VARIABLE bahamutGitCommitDate
        ERROR_QUIET
        OUTPUT_STRIP_TRAILING_WHITESPACE
    )
endif()

if("$ENV{BAHAMUT_REQUIRE_GIT_METADATA}" STREQUAL "1")
    if(NOT GIT_EXECUTABLE OR NOT bahamutGitDescribeResult STREQUAL "0"
        OR NOT bahamutGitBranchResult STREQUAL "0"
        OR NOT bahamutGitCommitDateResult STREQUAL "0"
        OR NOT bahamutGitDescribe OR NOT bahamutGitBranch OR NOT bahamutGitCommitDate)
        message(FATAL_ERROR "Docker revision requires resolvable Git metadata")
    endif()
    if(bahamutGitDescribe MATCHES "-dirty$")
        message(FATAL_ERROR "Docker revision requires a clean tracked source tree")
    endif()
endif()

if(NOT bahamutGitDescribe)
    set(bahamutGitDescribe "unknown")
endif()
if(NOT bahamutGitBranch)
    set(bahamutGitBranch "unknown")
endif()
if(NOT bahamutGitCommitDate)
    set(bahamutGitCommitDate "unknown")
endif()

# Escape backslash then double-quote so these values are safe inside the
# generated C++ string literals. Git accepts branch names such as
# review"break, which would otherwise terminate the literal early.
function(bahamut_escape_cxx_literal outVar value)
    string(REPLACE "\\" "\\\\" escaped "${value}")
    string(REPLACE "\"" "\\\"" escaped "${escaped}")
    set(${outVar} "${escaped}" PARENT_SCOPE)
endfunction()

bahamut_escape_cxx_literal(BAHAMUT_GIT_DESCRIBE "${bahamutGitDescribe}")
bahamut_escape_cxx_literal(BAHAMUT_GIT_BRANCH "${bahamutGitBranch}")
bahamut_escape_cxx_literal(BAHAMUT_GIT_COMMIT_DATE "${bahamutGitCommitDate}")
configure_file("${BAHAMUT_VERSION_IN}" "${BAHAMUT_VERSION_OUT}" @ONLY)
