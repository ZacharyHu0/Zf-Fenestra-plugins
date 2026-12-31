/* Zf C3.01 still-image hook slots (58 RAM function-pointer gates).
 *
 * The first 51 entries are copied verbatim from the verified Zf spectral-film
 * plugin slot table:
 *   plugin/zf-spectral-filmsim/src/wlm-spectral-film-v1/source/sdk/modules/spectralfilm/slots.h
 * which in turn records them from the verified aspect-stamp-r71 build for the
 * same Zf C3.01 firmware (application SHA-256 6891edd2...fe08).
 *
 * v7 diagnostic adds the 7 preview-complement slots whose stock value is
 * 0x40e74e84 (preview conditional-true trampoline). They come from the frozen
 * full-EG second initialization as recorded by the date-stamp preview work:
 *   reports/cross-shared/date-stamp-zf-extras-e4-20261104.md
 *   deliverables/date-stamp-zf-c301-jpg-extras-e4r-20261104/source/slots.h
 * (addresses 0xa02bdfc08, 0xa02be2c38, 0xa02be68f0, 0xa02bed710,
 *  0xa02bf4108, 0xa02bf6cd8, 0xa02bfdb18). Runtime refresh_hooks still requires
 * current == expected before any CAS, so a mismatched preimage is skipped.
 *
 * Each slot is a RAM-resident function pointer whose stock value is verified
 * before interception. The new plugin never patches ROM code; it performs an
 * atomic compare-and-swap on these slots and chains to the original pointer.
 */
#ifndef ZF_HOOK_SLOTS_H
#define ZF_HOOK_SLOTS_H
#include <stdint.h>
#define FILM_HDF_GATES 58u
static const uint64_t film_hdf_slots[FILM_HDF_GATES]={UINT64_C(0xa02bdf428),UINT64_C(0xa02bdf440),UINT64_C(0xa02bdf458),UINT64_C(0xa02bdf488),UINT64_C(0xa02bdfba8),UINT64_C(0xa02bdfbc0),UINT64_C(0xa02bdfbd8),UINT64_C(0xa02be2470),UINT64_C(0xa02be2488),UINT64_C(0xa02be24b8),UINT64_C(0xa02be2bf0),UINT64_C(0xa02be2c08),UINT64_C(0xa02be6110),UINT64_C(0xa02be6128),UINT64_C(0xa02be6140),UINT64_C(0xa02be6170),UINT64_C(0xa02be6890),UINT64_C(0xa02be68a8),UINT64_C(0xa02be68c0),UINT64_C(0xa02be7f18),UINT64_C(0xa02be7f30),UINT64_C(0xa02be7f60),UINT64_C(0xa02bed140),UINT64_C(0xa02bed170),UINT64_C(0xa02bed6e0),UINT64_C(0xa02bf3928),UINT64_C(0xa02bf3940),UINT64_C(0xa02bf3958),UINT64_C(0xa02bf3988),UINT64_C(0xa02bf40a8),UINT64_C(0xa02bf40c0),UINT64_C(0xa02bf40d8),UINT64_C(0xa02bf66f0),UINT64_C(0xa02bf6738),UINT64_C(0xa02bf6c90),UINT64_C(0xa02bfd338),UINT64_C(0xa02bfd350),UINT64_C(0xa02bfd368),UINT64_C(0xa02bfd398),UINT64_C(0xa02bfdab8),UINT64_C(0xa02bfdad0),UINT64_C(0xa02bfdae8),UINT64_C(0xa02c00718),UINT64_C(0xa02c00760),UINT64_C(0xa02c028b0),UINT64_C(0xa02c028f8),UINT64_C(0xa02c05c90),UINT64_C(0xa02c05cd8),UINT64_C(0xa02c097f0),UINT64_C(0xa02c09838),UINT64_C(0xa02c0b088),UINT64_C(0xa02bdfc08),UINT64_C(0xa02be2c38),UINT64_C(0xa02be68f0),UINT64_C(0xa02bed710),UINT64_C(0xa02bf4108),UINT64_C(0xa02bf6cd8),UINT64_C(0xa02bfdb18)};
static const uint64_t film_hdf_expected[FILM_HDF_GATES]={UINT64_C(0x40e73990),UINT64_C(0x40e740bc),UINT64_C(0x40e7432c),UINT64_C(0x40e74e60),UINT64_C(0x40e739b4),UINT64_C(0x40e740e0),UINT64_C(0x40e74350),UINT64_C(0x40e73990),UINT64_C(0x40e7432c),UINT64_C(0x40e74e60),UINT64_C(0x40e739b4),UINT64_C(0x40e74350),UINT64_C(0x40e73990),UINT64_C(0x40e740bc),UINT64_C(0x40e7432c),UINT64_C(0x40e74e60),UINT64_C(0x40e739b4),UINT64_C(0x40e740e0),UINT64_C(0x40e74350),UINT64_C(0x40e734c4),UINT64_C(0x40e73e18),UINT64_C(0x40e7461c),UINT64_C(0x40e73990),UINT64_C(0x40e74e60),UINT64_C(0x40e739b4),UINT64_C(0x40e73990),UINT64_C(0x40e740bc),UINT64_C(0x40e7432c),UINT64_C(0x40e74e60),UINT64_C(0x40e739b4),UINT64_C(0x40e740e0),UINT64_C(0x40e74350),UINT64_C(0x40e73990),UINT64_C(0x40e74e60),UINT64_C(0x40e739b4),UINT64_C(0x40e73990),UINT64_C(0x40e740bc),UINT64_C(0x40e7432c),UINT64_C(0x40e74e60),UINT64_C(0x40e739b4),UINT64_C(0x40e740e0),UINT64_C(0x40e74350),UINT64_C(0x40e734c4),UINT64_C(0x40e7461c),UINT64_C(0x40e734c4),UINT64_C(0x40e7461c),UINT64_C(0x40e734c4),UINT64_C(0x40e7461c),UINT64_C(0x40e734c4),UINT64_C(0x40e7461c),UINT64_C(0x40e77904),UINT64_C(0x40e74e84),UINT64_C(0x40e74e84),UINT64_C(0x40e74e84),UINT64_C(0x40e74e84),UINT64_C(0x40e74e84),UINT64_C(0x40e74e84),UINT64_C(0x40e74e84)};
#endif
