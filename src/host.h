#pragma once
#include <windows.h>
#ifdef __cplusplus
extern "C" {
#endif
void *bz_seed_warp(void);
void bz_release_seed(void *seed);
HWND bz_create(BOOL hybrid, BOOL dark);
void bz_set_dark(BOOL dark);
void bz_request(void);
int bz_run(void (*draw)(void *), void *user);
void bz_destroy(void);
void *bz_context(void);
void *bz_text(void);
void *bz_active(void);
void *bz_root(void);
void *bz_chain(void *surface);
HRESULT bz_format(void *surface, UINT format);
BOOL bz_software(void);
HRESULT bz_present(void);
HRESULT bz_finish(void *surface);
HRESULT bz_prepare_gpu(UINT width, UINT height, UINT dpi, void **out, UINT *vendor);
HRESULT bz_gpu_context(void *candidate, void *active, void **context);
HRESULT bz_publish(void *candidate, void *active);
void bz_discard_gpu(void *candidate);
#ifdef __cplusplus
}
#endif
