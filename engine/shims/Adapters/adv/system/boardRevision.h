// SPDX-License-Identifier: GPL-3.0-only
//
// Host replacement for the firmware's Adapters/adv/system/boardRevision.h,
// which reads the revision from the device's flash. The file that includes it
// lies beside it, so include order cannot shadow it: engine/CMakeLists.txt
// includes this one ahead of that file, and the guard does the rest.
#ifndef ADV_BOARD_REVISION_H
#define ADV_BOARD_REVISION_H

#include <stdint.h>

// The first board, the one with both memory chips: all of the sample memory.
static inline uint8_t advReadBoardRevision(void) { return 0; }

#endif
