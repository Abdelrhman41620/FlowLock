#pragma once
#include <string>

// FlowLock as a Windows service: the engine keeps enforcing after the window
// closes, and the window becomes a client that asks over a named pipe.
namespace svc {

// Register the service with the service manager. Needs administrator rights.
bool Install(std::wstring& err);
bool Uninstall(std::wstring& err);

// Run as the service the manager started. Blocks until the manager stops it.
int Run();

// True when the service is installed and running. The window checks this before
// starting its own engine: two engines shaping the same packets is a fight the
// user would feel as broken internet.
bool ServiceRunning();

// Ask the service manager to start the installed service and wait for it to
// reach running. True only when it really is running: the web UI's one
// lifecycle action is checked against this answer, so a start that did not
// happen is never shown as one.
bool Start(std::string& err);

// One request over the pipe, with the connect retried while the service is
// between clients: the service listens for one window at a time, so a client
// that arrives in the instant it is re-arming has to wait, not fail.
bool Call(const std::string& request, std::string& reply, std::wstring& err);

}  // namespace svc
