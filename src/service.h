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

}  // namespace svc
