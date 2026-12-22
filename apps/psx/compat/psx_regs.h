/* PlayStation app: forced into every core file (-include). The RV32 recompiler runs generated
 * code with sp just below psxRegs (interrupt frames land in the 512 bytes under it), and the
 * launcher's hardware stack guard wants sp inside the running task's stack. pcsx-esp32 puts
 * psxRegs in a static task stack; an app can't, so psxRegs and the two GTE words after it
 * (rv32rec_gte_known / _unr at psxRegs + 880 / 884, PCSX_CPU0_STACK_REGS layout) live in a
 * block on psx_run()'s stack (psx_run.c), reached through these pointers. */
#pragma once
#define psxRegs (*psx_regs_ptr)
#define rv32rec_gte_known (*psx_gte_known_ptr)
#define rv32rec_gte_unr (*psx_gte_unr_ptr)
