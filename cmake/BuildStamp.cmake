# Writes OUT: the git commit and the UTC date and time of this build, for the About sheet.
# Runs as a build step on every build, not at configure, so a rebuild after a pull or a new
# commit never shows the commit or time of an older CMake configure.
#
#   cmake -DSOURCE_DIR=<repo> -DGIT_EXECUTABLE=<git or empty> -DOUT=<header> -P BuildStamp.cmake

set(buildId "")
if(GIT_EXECUTABLE AND EXISTS "${SOURCE_DIR}/.git")
    execute_process(
        COMMAND "${GIT_EXECUTABLE}" rev-parse --short HEAD
        WORKING_DIRECTORY "${SOURCE_DIR}"
        OUTPUT_VARIABLE buildId
        OUTPUT_STRIP_TRAILING_WHITESPACE
        ERROR_QUIET)
    # Uncommitted changes to tracked files: the build is not exactly that commit.
    execute_process(
        COMMAND "${GIT_EXECUTABLE}" status --porcelain --untracked-files=no
        WORKING_DIRECTORY "${SOURCE_DIR}"
        OUTPUT_VARIABLE localChanges
        OUTPUT_STRIP_TRAILING_WHITESPACE
        ERROR_QUIET)
    if(NOT buildId STREQUAL "" AND NOT localChanges STREQUAL "")
        string(APPEND buildId "-dirty")
    endif()
endif()
string(TIMESTAMP buildDate "%Y-%m-%d" UTC)
string(TIMESTAMP buildTime "%H:%M" UTC)

set(content "#ifndef BUILDSTAMP_H
#define BUILDSTAMP_H

// Generated at build time by cmake/BuildStamp.cmake. Do not edit.

namespace BuildStamp {

inline constexpr const char *buildId() { return \"${buildId}\"; }
inline constexpr const char *buildDate() { return \"${buildDate}\"; }
inline constexpr const char *buildTime() { return \"${buildTime}\"; } // UTC

} // namespace BuildStamp

#endif
")

# Unchanged within the same minute and commit: leave the file alone so nothing recompiles.
set(previous "")
if(EXISTS "${OUT}")
    file(READ "${OUT}" previous)
endif()
if(NOT previous STREQUAL content)
    file(WRITE "${OUT}" "${content}")
endif()
