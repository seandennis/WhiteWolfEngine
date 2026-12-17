#pragma once

// The one place that includes miniaudio. The library is compiled from an implementation file that the build writes
// (CMake/WhiteWolfThirdParty.cmake), and the features that the engine leaves out of it are switched off by
// definitions that the library's target gives every file that includes it: they change the size of miniaudio's
// structures, so a file that did not see them would disagree with the library about their layout (D-128).
#include <miniaudio.h>
