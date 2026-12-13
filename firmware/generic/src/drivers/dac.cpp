#include "dac.h"
extern "C"
{
    #include <gd32vf103.h>
}

void dac::setFadeQ15(uint32_t f) { fadeQ15 = f ; }

void dac::dac_out(uint16_t d0, uint16_t d1)
{
  // step the fade toward its target (1/256 per sample => ~256 samples full range)
  // the +/-1 bias guarantees convergence when |target-fade| < 256
  int32_t fd = (int32_t)fadeTargetQ15 - (int32_t)fadeQ15 ;
  if (fd) {
    int32_t f = (int32_t)fadeQ15 + (fd >> 8) + (fd > 0) - (fd < 0) ;
    if (f < 0) f = 0 ;
    if (f > 32768) f = 32768 ;
    fadeQ15 = (uint32_t)f ;
  }

  // per-card I/O compensation (calpage): offset + gain Q14, clamped 0..4095
  // so a gain > 1.0 clips instead of wrapping the 12-bit DAC register
  if (calEn && !calBypass) {
    int32_t v ;
    v = ((int32_t)d0 + (int32_t)calOff[0]) * (int32_t)calGain[0] >> 14 ;
    d0 = (uint16_t)(v < 0 ? 0 : (v > 4095 ? 4095 : v)) ;
    v = ((int32_t)d1 + (int32_t)calOff[1]) * (int32_t)calGain[1] >> 14 ;
    d1 = (uint16_t)(v < 0 ? 0 : (v > 4095 ? 4095 : v)) ;
  }

  // global fade around the 2048 midpoint (0V) - fade to 0 must give 0V at the
  // output, not full-scale (the DAC is inverted by the op amp)
  d0 = (uint16_t)(2048 + ((int32_t)(d0 - 2048) * (int32_t)fadeQ15 >> 15)) ;
  d1 = (uint16_t)(2048 + ((int32_t)(d1 - 2048) * (int32_t)fadeQ15 >> 15)) ;

  // latch the sample; TIMER6 TRGO converts it at the next audio-rate tick
  // (one sample of pipeline latency, hardware-synchronized, both channels
  // converted at exactly the same instant)
  dac_data_set(DAC0, DAC_ALIGN_12B_R, 4095 - d0); // inverted due to inverting op amp
  dac_data_set(DAC1, DAC_ALIGN_12B_R, 4095 - d1); // inverted due to inverting op amp
}

void dac::init(void)
{
  // Triggered by TIMER6 TRGO (the audio-rate timer): each trigger converts
  // the current data register, exactly once per audio sample. dac_out() just
  // latches the new sample; no software trigger is needed (and software
  // triggering from the ISR added jitter to the sample timing).
  dac_deinit();
  dac_trigger_source_config(DAC0, DAC_TRIGGER_T6_TRGO);
  dac_trigger_enable(DAC0);
  dac_wave_mode_config(DAC0, DAC_WAVE_DISABLE);
  dac_output_buffer_enable(DAC0);
  dac_enable(DAC0);

  dac_trigger_source_config(DAC1, DAC_TRIGGER_T6_TRGO);
  dac_trigger_enable(DAC1);
  dac_wave_mode_config(DAC1, DAC_WAVE_DISABLE);
  dac_output_buffer_enable(DAC1);
  dac_enable(DAC1);
}