# The package is only a package if the window is in it. This runs right after
# the page is copied beside the exe, and stops the build if it did not land.
if(NOT EXISTS "${PAGE}")
  message(FATAL_ERROR "ui-web/index.html is not beside the exe: this package would open the built-in window, not the page")
endif()
