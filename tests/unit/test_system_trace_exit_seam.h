/*
 * Seam of tests/unit/test_system_trace_exit.cpp: put in front of src/mss32/system_trace.cpp (g++ -include), so its calls of
 * the trace functions of Windows go to the fakes of the test. No kernel trace is started, no administrator rights are needed.
 */

#ifndef TEST_SYSTEM_TRACE_EXIT_SEAM_H
#define TEST_SYSTEM_TRACE_EXIT_SEAM_H

#include <winsock2.h>
#include <windows.h>
#include <evntrace.h>
#include <evntcons.h>

ULONG WINAPI test_StartTraceW(PTRACEHANDLE session, LPCWSTR name, PEVENT_TRACE_PROPERTIES properties);
ULONG WINAPI test_ControlTraceW(TRACEHANDLE session, LPCWSTR name, PEVENT_TRACE_PROPERTIES properties, ULONG code);
TRACEHANDLE WINAPI test_OpenTraceW(PEVENT_TRACE_LOGFILEW log);
ULONG WINAPI test_ProcessTrace(PTRACEHANDLE handles, ULONG count, LPFILETIME start, LPFILETIME end);
ULONG WINAPI test_CloseTrace(TRACEHANDLE handle);

#define StartTraceW     test_StartTraceW
#define ControlTraceW   test_ControlTraceW
#define OpenTraceW      test_OpenTraceW
#define ProcessTrace    test_ProcessTrace
#define CloseTrace      test_CloseTrace

#endif
