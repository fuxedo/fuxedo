// This file is part of Fuxedo
// Copyright (C) 2026 Aivars Kalvans <aivars.kalvans@gmail.com>

// Every shipped command is a thin C wrapper: the tool itself lives in
// libfuxedo behind an extern "C" entry point, so the binaries stay
// small and need no C++ runtime of their own.

extern int TOOL_ENTRY(int argc, char **argv);

int main(int argc, char **argv) { return TOOL_ENTRY(argc, argv); }
