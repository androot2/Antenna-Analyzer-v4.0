/*
 *   (c) Yury Kuchura
 *   kuchura@gmail.com
 *
 *   This code can be used on terms of WTFPL Version 2 (http://www.wtfpl.net/).
 */

#ifndef BITMAPS_H_INCLUDED
#define BITMAPS_H_INCLUDED

#include <stdint.h>

//extern const unsigned char example_bmp[];
//extern const unsigned int example_bmp_size;
extern const unsigned char logo_bmp[];
extern const unsigned int logo_bmp_size;
extern const unsigned char logo_bmp2[];
extern const unsigned int logo_bmp2_size;

// Tiles of the main menu (tiles.h, tools/icon/tiles.py)
extern const uint32_t tile_pal[3][256];
extern const unsigned char tile_audio_gen[], tile_sstv_tx[], tile_cw_beacon[], tile_rtty_tx[], tile_cw_trainer[], 
    tile_rtty_rx[], tile_psk31_rx[], tile_aprs_rx[], tile_dtmf[], tile_scope[], 
    tile_ncdxf[], tile_band_noise[], tile_ant_pattern[], tile_a_b_test[], tile_band_info[], 
    tile_calculator[], tile_trap[], tile_ferrite[], tile_attenuator[], tile_self_test[],
    tile_freq_sweep[], tile_single_freq[], tile_multi_swr[], tile_tune_swr[], tile_ant_report[],
    tile_dipole_trim[], tile_feedpoint_z[], tile_unun_balun[], tile_stub_match[], tile_time_log[],
    tile_tdr_mode[], tile_cable_loss[], tile_cable_vf[], tile_cable_z0[], tile_stub_cut[],
    tile_l_c_meter[], tile_coil_choke[], tile_core[], tile_quartz_data[], tile_xtal_sort[],
    tile_s21_gain[], tile_filter[], tile_amp_gain[], tile_rf_gen[], tile_sweep_gen[],
    tile_sdr_rx[], tile_find_signal[], tile_rf_level[], tile_freq_meter[], tile_harmonics[],
    tile_wspr[], tile_sstv[], tile_morse[], tile_dsp[], tile_snapshot[],
    tile_usb_hs[], tile_tetris[], tile_3d_cube[], tile_flip_screen[], tile_config[];

#endif
