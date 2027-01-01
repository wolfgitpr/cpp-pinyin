# Smoke the benchmark without timing assertions. One CTest entry exercises the healthy path and each error
# path independently, so a nonzero exit cannot be credited to the wrong failure. Keeps the registered test
# count/tag matrix unchanged.
if (NOT DEFINED BENCHMARK OR NOT DEFINED BINARY_DIR)
    message(FATAL_ERROR "BenchmarkSmoke wrapper requires BENCHMARK and BINARY_DIR")
endif ()

function(run_bench out_var err_var rc_var)
    execute_process(
            COMMAND "${BENCHMARK}" ${ARGN}
            WORKING_DIRECTORY "${BINARY_DIR}/bin"
            RESULT_VARIABLE _rc
            OUTPUT_VARIABLE _out
            ERROR_VARIABLE _err)
    set(${out_var} "${_out}" PARENT_SCOPE)
    set(${err_var} "${_err}" PARENT_SCOPE)
    set(${rc_var} "${_rc}" PARENT_SCOPE)
endfunction()

# 1. Normal brief run: exit 0, visible summary/marker, nonempty machine-readable report with schema.
set(_report "${BINARY_DIR}/benchmark-report.json")
file(REMOVE "${_report}")
run_bench(_normal_out _normal_err _normal_rc --brief --json "${_report}")
if (NOT _normal_rc EQUAL 0)
    message(FATAL_ERROR "BenchmarkSmoke: normal run exited ${_normal_rc}\n${_normal_out}\n${_normal_err}")
endif ()
if (NOT EXISTS "${_report}")
    message(FATAL_ERROR "BenchmarkSmoke: normal run exited 0 but did not write ${_report}")
endif ()
file(READ "${_report}" _report_text)
string(FIND "${_report_text}" "\"schema\": 1" _schema_at)
string(FIND "${_report_text}" "\"cases\":" _cases_at)
if (_schema_at EQUAL -1 OR _cases_at EQUAL -1)
    message(FATAL_ERROR "BenchmarkSmoke: report lacks schema/cases:\n${_report_text}")
endif ()
string(FIND "${_normal_out}" "BENCH " _marker_at)
if (_marker_at EQUAL -1)
    message(FATAL_ERROR "BenchmarkSmoke: normal run printed no BENCH marker/summary:\n${_normal_out}")
endif ()
message(STATUS "${_normal_out}${_normal_err}")

# 2. Unwritable JSON report alone.
run_bench(_json_out _json_err _json_rc --brief --json "${BINARY_DIR}/no-such-benchmark-dir/report.json")
if (_json_rc EQUAL 0)
    message(FATAL_ERROR "BenchmarkSmoke: an unwritable --json still exited 0")
endif ()
string(FIND "${_json_err}" "ERROR: cannot write" _json_error_at)
if (_json_error_at EQUAL -1)
    message(FATAL_ERROR "BenchmarkSmoke: missing --json write diagnostic\n${_json_err}")
endif ()

# 3. Unreadable comparison baseline alone.
run_bench(_missing_out _missing_err _missing_rc --brief --compare "${BINARY_DIR}/no-such-benchmark-baseline.json")
if (_missing_rc EQUAL 0)
    message(FATAL_ERROR "BenchmarkSmoke: an unreadable --compare still exited 0")
endif ()
string(FIND "${_missing_out}" "BENCH_COMPARE error=1" _missing_marker_at)
if (_missing_marker_at EQUAL -1)
    message(FATAL_ERROR "BenchmarkSmoke: missing BENCH_COMPARE error marker\n${_missing_out}")
endif ()

# 4. Parseable baseline whose cases are all absent from this run: zero comparisons is not a successful compare.
set(_ghost "${BINARY_DIR}/benchmark-ghost-baseline.json")
file(WRITE "${_ghost}" "{\n \"repeats\": 1,\n \"cases\": [\n  {\"name\": \"ghost-only-case\", \"median_us\": 1.0, \"min_us\": 1.0, \"noisy\": false}\n ]\n}\n")
run_bench(_ghost_out _ghost_err _ghost_rc --brief --compare "${_ghost}")
if (_ghost_rc EQUAL 0)
    message(FATAL_ERROR "BenchmarkSmoke: a baseline with no common cases still exited 0")
endif ()
string(FIND "${_ghost_out}" "reason=no-common-cases" _ghost_marker_at)
if (_ghost_marker_at EQUAL -1)
    message(FATAL_ERROR "BenchmarkSmoke: zero-comparison failure lacks no-common-cases marker\n${_ghost_out}")
endif ()
