program halanalog(output);
{ ADC, DAC, PWM, pulse counter and 1-Wire groups with the values that the simulated hardware has by default. }
const
{$include 'hal_const.inc'}
var
  samples: array [1..8] of integer;
  i, h, v, hi, lo, count, ow: integer;
  raw, mv, rail: uint32;
  present, bit: boolean;
  sp: array [1..9] of char;
{$include 'hal_adc.inc'}
{$include 'hal_dac.inc'}
{$include 'hal_pwm.inc'}
{$include 'hal_counter.inc'}
{$include 'hal_onewire.inc'}

procedure check(what: integer; code: integer);
begin
  if code <> hal_ok then
    writeln('FAIL ', what: 1, ' status ', code: 1)
end;

begin
  { ADC: pin 2 is channel 2 }
  check(1, hal_adc_init(2, 12, 3300, hal_adc_ref_default, 1000, h));
  check(2, hal_adc_read_raw(h, raw));
  check(3, hal_adc_read_mv(h, mv));
  writeln('raw in range ', (raw >= 0) and (raw <= 4095));
  writeln('mv in range ', (mv >= 0) and (mv <= 3300));
  check(4, hal_adc_read_burst(h, samples[1], 8, 1000));
  check(5, hal_adc_read_avg(h, 4, raw));
  check(6, hal_adc_read_mv_cal(h, mv));
  check(7, hal_adc_read_temp_cdeg(v));
  writeln('chip temperature plausible ', (v > 0) and (v < 12000));
  check(8, hal_adc_read_vref_mv(rail));
  writeln('vref ', rail: 1);
  check(9, hal_adc_read_vdd_mv(rail));
  writeln('vdd ', rail: 1);
  check(10, hal_adc_read_vbat_mv(rail));
  writeln('vbat plausible ', (rail > 1000) and (rail < 6000));
  check(11, hal_adc_deinit(h));
  writeln('bad handle ', hal_adc_read_raw(h, raw): 1);

  { DAC }
  check(12, hal_dac_init(0, 8));
  check(13, hal_dac_write(0, 128));
  check(14, hal_dac_deinit(0));

  { PWM }
  check(15, hal_pwm_init(5, 1000, 10, h));
  writeln('max duty ', hal_pwm_max_duty(h): 1);
  check(16, hal_pwm_set_duty(h, 512));
  check(17, hal_pwm_set_percent(h, 25));
  check(18, hal_pwm_set_freq(h, 2000));
  check(19, hal_pwm_set_invert(h, true));
  check(20, hal_pwm_start(h));
  check(21, hal_pwm_tone(h, 440));
  check(22, hal_pwm_stop(h));
  check(23, hal_pwm_deinit(h));

  { pulse counter on pin 6 }
  check(24, hal_counter_init(6, hal_pin_none, hal_counter_rising, 0, true, h));
  check(25, hal_counter_read(h, count));
  writeln('count ', count: 1);
  check(26, hal_counter_reset(h));
  check(27, hal_counter_deinit(h));

  { 1-Wire: two DS18B20 sensors answer a reset }
  check(28, hal_onewire_init(7, ow));
  check(29, hal_onewire_reset(ow, present));
  writeln('presence ', present);
  check(30, hal_onewire_write_byte(ow, 51));
  check(31, hal_onewire_read_byte(ow, v));
  writeln('family code ', v: 1);
  check(32, hal_onewire_write_bit(ow, true));
  check(33, hal_onewire_read_bit(ow, bit));
  check(34, hal_onewire_deinit(ow));
  writeln('done')
end.
