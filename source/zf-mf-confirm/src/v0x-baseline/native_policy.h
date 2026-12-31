#ifndef MF_RESEARCH_POLICY_H
#define MF_RESEARCH_POLICY_H
#include <stdint.h>
#include <stdatomic.h>
#define FM_MAGIC UINT64_C(0x5a464d46434f4e32)
typedef struct {
 uint64_t magic,code_base;
 uint32_t prepared,installed;
 _Atomic uint32_t enabled;
 uint32_t error;
 uint64_t gate_calls,gate_accept,migrated,threshold_accept;
 uint64_t last_direction,last_admission;
 uint64_t graphical_page;
 uint32_t graphical_mode;
 /* The stock renderer is fed once per AF update, while the no-CPU gate can
  * briefly observe the producer between two result publications.  Keep the
  * admission decision stable across those short publication gaps. */
 uint32_t qualify_state;
} FmState;
#endif
