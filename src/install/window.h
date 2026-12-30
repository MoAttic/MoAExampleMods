/* The window of the wizard. Each system has its own file for it. */
#ifndef INSTALL_WINDOW_H
#define INSTALL_WINDOW_H

/* Shows the wizard until the user closes it. Answers the exit code: 1 with the reason on the error stream when no window opens. */
[[nodiscard]] int window_run(const char *version);

#endif
