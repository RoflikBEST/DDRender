@mainpage Overview

This is the main page of the documentation of the [DDRender source code](../docs/ddrender/ARCHITECTURE.md).

# Structure

The `src` folder is structured into several folders as follows:

- android: Platform-specific code for Android systems.
- base: Cross-platform abstraction layer. Contains many utility functions and abstracts most platform-specific code. Contains functions for string manipulation, IO, filesystem, time, networking, threading, debugging, secure random, hashes etc. Also contains general purpose types and functions for mathematics, 2D/3D/4D vectors, and colors.
- engine: Demo format, graphics, audio, video export, input, file storage and shared runtime services.
- game: Demo playback, snapshot interpretation, map rendering, camera, effects and user interface.
- macos: Platform-specific code for macOS systems.
- rust-bridge: Glue to bridge Rust and C++ code.
- test: Unit tests.
- tools: Additional tools for utility and testing.

Refer to the list of <a href="topics.html">**Topics**</a> for a structured overview of all documented types and functions.

# Documentation

We use [doxygen](https://www.doxygen.nl/) to generate this code documentation.
The documentation is updated regularly and available at https://codedoc.ddnet.org/

To generate the documentation locally, install doxygen, then run `doxygen` within the project folder.
The documentation will be written to the `docs` folder.

# Resources

- [Development page on the DDNet Wiki](https://wiki.ddnet.org/wiki/Development)
- [Extra tools pages on the DDNet Wiki](https://wiki.ddnet.org/wiki/Extra_tools)
