# env loop 2026-11-11T10:25:52Z

## baseline
- env:  
- alive=none draws=32 exit=1 signal=0 YMAX=?

## gralloc_linear
- env: FD_GRALLOC_FORCE_LINEAR=1 
- alive=none draws=31 exit=1 signal=0 YMAX=?

## zink_norp
- env: ZINK_DEBUG=norp 
- alive=none draws=30 exit=1 signal=0 YMAX=?

## linear_plus_norp
- env: FD_GRALLOC_FORCE_LINEAR=1 ZINK_DEBUG=norp 
- alive=none draws=29 exit=1 signal=0 YMAX=?

## kopper_off
- env: LIBGL_KOPPER_DISABLE=true 
- alive=none draws=30 exit=1 signal=0 YMAX=?

## ubwc_hint
- env: FD_DEV_FEATURES=enable_tp_ubwc_flag_hint=1 
- alive=none draws=30 exit=1 signal=0 YMAX=?

loop2 finished 2026-11-11T10:35:36Z
